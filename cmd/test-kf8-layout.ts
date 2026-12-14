import {deflateSync,crc32} from "node:zlib";
import {readFileSync, writeFileSync, mkdirSync, mkdtempSync, copyFileSync, unlinkSync} from "node:fs";
import {join,resolve,dirname,basename} from "node:path";
import {spawnSync} from "node:child_process";
import assert from "node:assert/strict";

// Run from repo root with bun cmd/test-kf8-layout.ts [book.azw3 ...].
// All generated data, including the optional local font, stays in out/.
const exe = resolve(process.env.SUMATRA_EXE || "out/dbg64/SumatraPDF-Plus.exe");
mkdirSync("out",{recursive:true});
const dir = mkdtempSync(resolve("out/kf8-qa-"));
console.log(dir);
function num(n:number) {
    const bytes=[128|(n&127)];
    while(n>>=7) bytes.unshift(n&127);
    return bytes;
}
// One SKEL and one FRAG. The fragment is inserted before </body>.
function index(pos:number,len:number) {
    const header=Buffer.alloc(56);
    header.write("INDX"); header.writeUInt32BE(56,4); header.writeUInt32BE(1,24);
    const tagx=Buffer.from([84,65,71,88,0,0,0,20,0,0,0,1,1,1,1,0,6,2,2,0]);
    const meta=Buffer.concat([header,tagx]);
    const name=Buffer.from(String(pos));
    const row=Buffer.from([name.length,...name,3,...num(1),...num(0),...num(len)]);
    header.writeUInt32BE(header.length+row.length,20);
    return [meta, Buffer.concat([header,row,Buffer.from("IDXT"),Buffer.from([0,56])])];
}
function redSquare(paper=false) {
    const u32=(n:number)=>{const b=Buffer.alloc(4);b.writeUInt32BE(n);return b};
    function chunk(type:string, data:Buffer){
        const payload=Buffer.concat([Buffer.from(type),data]);
        return Buffer.concat([u32(data.length),payload,u32(crc32(payload))]);
    }
    const row=Buffer.concat([Buffer.of(0),Buffer.alloc(384,Buffer.of(255,0,0))]);
    const rows=Array(128).fill(row);
    if(paper) {
        row.fill(255,1);
        for(let y=22;y<106;y+=12) for(let i=y;i<y+4;i++) rows[i]=Buffer.from(row).fill(0,61,325);
    }
    return Buffer.concat([Buffer.from("89504e470d0a1a0a","hex"),
        chunk("IHDR",Buffer.concat([u32(128),u32(128),Buffer.of(8,2,0,0,0)])),
        chunk("IDAT",deflateSync(Buffer.concat(rows))),chunk("IEND",Buffer.alloc(0))]);
}
function fixture(name:string, family:string, font?:Buffer, markup?:string, rules="", svg="",paper=false) {
    const start='<html><head><link rel="stylesheet" href="kindle:flow:0001?mime=text/css"/></head><body>';
    const skeleton=Buffer.from(start+"</body></html>");
    const body=Buffer.from(markup??'<p class="sample">中文排版测试春夏秋冬</p>');
    const css=Buffer.from((font?'@font-face{font-family:TestFace;src:url("kindle:embed:0001?mime=font/ttf")}':'')+
        '.sample{font-size:1.5em;font-family:'+family+'}'+rules);
    const html=Buffer.concat([skeleton,body]);
    const text=Buffer.concat([html,css,Buffer.from(svg)]);
    const h=Buffer.alloc(300);
    h.writeUInt16BE(1); h.writeUInt32BE(text.length,4); h.writeUInt16BE(1,8);h.writeUInt16BE(4096,10);h.write("MOBI",16);
    for(const [offset,value] of [[20,264],[24,2],[28,65001],[36,8],[108,2],[168,0xffffffff],[192,3],[196,2],[244,0xffffffff],[248,4],[252,6]]) h.writeUInt32BE(value,offset);
    const d=Buffer.alloc(svg?36:28);
    d.write("FDST");d.writeUInt32BE(12,4);d.writeUInt32BE(svg?3:2,8);d.writeUInt32BE(html.length,16);d.writeUInt32BE(html.length,20);d.writeUInt32BE(html.length+css.length,24);
    if(svg){
        h.writeUInt32BE(3,196);
        d.writeUInt32BE(html.length+css.length,28);
        d.writeUInt32BE(text.length,32);
    }
    let resource=markup?redSquare(paper):Buffer.from("NULL");
    if(font) {
        const f=Buffer.alloc(24);
        f.write("FONT");f.writeUInt32BE(font.length,4);f.writeUInt32BE(1,8);f.writeUInt32BE(24,12);
        resource=Buffer.concat([f,deflateSync(font)]);
    }
    const records=[h,text,resource,d,...index(start.length,body.length),...index(0,skeleton.length),Buffer.from([233,142,13,10])];
    return writePalmBook(name+".azw3",records);
}
function writePalmBook(filename:string,records:Buffer[]) {
    const pdb=Buffer.alloc(80+8*records.length);
    pdb.write("Typography");pdb.write("BOOKMOBI",60);pdb.writeUInt16BE(records.length,76);
    let off=pdb.length;
    records.forEach((r,i)=>{pdb.writeUInt32BE(off,78+i*8);off+=r.length});
    const file=join(dir,filename);
    writeFileSync(file,Buffer.concat([pdb,...records]));
    return file;
}
let sequence=0;
let report="";
function render(book:string,page:number,probe=false,options:Record<string,string>={}) {
    const id=++sequence+"-"+basename(book).replace(/[^a-z0-9.-]+/gi,"_")+"-"+page;
    const bmp=join(dir,id+".bmp");
    const env:NodeJS.ProcessEnv={...process.env,SUMATRA_DUMP_RENDER_BMP:bmp,...options};
    if(probe) env.SUMATRA_TEST_KF8_EPUB="1";
    else delete env.SUMATRA_TEST_KF8_EPUB;
    const result=spawnSync(exe,["-appdata",dir,"-render",String(page),resolve(book)],{env,timeout:90000});
    assert.equal(result.status,0,id);
    const log=readFileSync(join(dirname(exe),"render_bench.txt"),"utf8");
    report=log;
    writeFileSync(join(dir,id+".txt"),log);
    assert.match(log,/light RenderPage .*bmp=1/);
    if(book.toLowerCase().endsWith(".azw3")) assert.match(log,/AZW3 engine=enginePdf ext=.azw3/i);
    if(probe){
        assert.match(log,/targets=\d+ invalid=0/);
        assert.equal(log.match(/toc=(\d+)/)?.[1],log.match(/targets=(\d+)/)?.[1]);
        assert.match(log,/unresolved=0/);
        assert.match(log,/save identical=1 clone=1/);
    }
    const pixels=readFileSync(bmp);
    console.log(id, pixels.length,log.match(/KF8 chapters=.*/)?.[0]||"");
    return pixels;
}
const kai=render(fixture("kai","STKai"),1);
const hei=render(fixture("hei","MYing Hei S"),1);
const fang=render(fixture("fang","STFangsong"),1);
const embedded=render(fixture("embedded","TestFace",readFileSync(join(process.env.WINDIR!,"Fonts/simkai.ttf"))),1);
const song=render(fixture("song","STSong"),1);
const missing=render(fixture("missing","UnavailableFace,SimSun"),1);
const faces=[kai,hei,fang,song];
for(let i=0;i<faces.length;i++) for(let j=0;j<i;j++) assert(!faces[i].equals(faces[j]),"indistinguishable font faces");
assert(embedded.equals(kai),"embedded KaiTi differs from system KaiTi");
assert(missing.equals(song),"missing font did not fall back to SimSun");
// Mixed filenames can select bilingual reader CSS even for a Chinese book.
const nested='<h1 class="sample"><span class="byline">序言</span><br/>研究的意义</h1><p><span class="byline">署名</span></p>';
const styled=(face:string)=>render(fixture("中文电子书排版字体样本测试-Z-Library-"+face,"SimHei",undefined,nested,
    ".byline{font-family:"+face+"}"),1);
assert(!styled("STKai").equals(styled("STSong")),"reader CSS overrode nested publisher faces");

function bounds(b:Buffer,red=false){
    const w=b.readInt32LE(18),h=b.readInt32LE(22),start=b.readUInt32LE(10),stride=(w*3+3)&~3;
    assert.equal(b.readUInt16LE(28),24);
    let left=w,right=-1,top=h,bottom=-1;
    for(let y=0;y<h;y++)for(let x=0;x<w;x++){
        const p=start+(h-1-y)*stride+x*3;
        if(red ? b[p+2]>200 && b[p+1]<60 && b[p]<60 : Math.min(b[p],b[p+1],b[p+2])<160){
            left=Math.min(left,x);right=Math.max(right,x);top=Math.min(top,y);bottom=Math.max(bottom,y);
        }
    }
    assert(right>=left,"blank page or missing marker");
    return {width:right-left+1,height:bottom-top+1,offset:(left+right+1-w)/2,top,bottom,h};
}
// MOBI 6 has no KF8 skeleton or CSS flows. Exercise the native formatter.
function classic(name:string,markup:string,cover=false,page=1,strategy=""){
    const text=Buffer.from("<html><body><div>"+markup+"</div></body></html>");
    const h=Buffer.alloc(300);
    h.writeUInt16BE(1);h.writeUInt32BE(text.length,4);h.writeUInt16BE(1,8);h.writeUInt16BE(4096,10);h.write("MOBI",16);
    for(const [offset,value] of [[20,232],[24,2],[28,65001],[36,6],[108,2],[168,0xffffffff],[244,0xffffffff]])
        h.writeUInt32BE(value,offset);
    const images=[redSquare(!!strategy)];
    if(cover){
        h.writeUInt32BE(0x40,128);
        h.write("EXTH",248);
        for(const [offset,value] of [[252,24],[256,1],[260,201],[264,12],[268,1]]) h.writeUInt32BE(value,offset);
        images.push(redSquare());
    }
    const book=writePalmBook(name+".mobi",[h,text,...images,Buffer.from([233,142,13,10])]);
    const pixels=render(book,page,false,{SUMATRA_RENDER_EXIT_AFTER_DUMP:"1",SUMATRA_TEST_MOBI_NOTES:"1",
        ...(strategy?{SUMATRA_TEST_EBOOK_IMAGES:strategy}:{}),
        ...(name.startsWith("widow-")?{SUMATRA_TEST_MOBI_TEXT:"1"}:{})});
    assert.match(report,/MOBI engine=engineMobi/);
    return pixels;
}
const chapterLabel="第一章\u00a0春夏秋冬";
function bodyPages(name:string,text:string){
    classic("widow-"+name,"<p>"+text+"</p>");
    const pages=Array.from(report.matchAll(/MOBI text begin \d+\r?\n([\s\S]*?)\r?\n  MOBI text end/g),
        m=>m[1].replace(/\s/g,""));
    assert.equal(pages.join(""),text,"text changed across a page boundary");
    return pages;
}
const han=Array.from({length:1260},(_,i)=>String.fromCharCode(0x4e00+i)).join("");
const capacity=bodyPages("capacity",han)[0].length;
if(capacity+5<han.length){
    const pages=bodyPages("short-tail",han.slice(0,capacity+5));
    assert(pages.length===2 && pages[1].length>5,"final line stranded alone");
}
const table=(align:string)=>'<table><tr><td rowspan="2">项目</td><td align="'+align+'">甲</td></tr>'+
    '<tr><td>乙</td></tr><tr><td colspan="2" align="center">合计</td></tr></table>';
assert(!classic("left-grid",table("left")).equals(classic("right-grid",table("right"))),
       "table alignment ignored");
const nestedGrid=(align:string)=>'<table><tr><td>分组</td><td>'+table(align)+'</td></tr></table>';
assert(!classic("nested-left",nestedGrid("left")).equals(classic("nested-right",nestedGrid("right"))),
       "nested cell alignment ignored");
const wrap=(side:string)=>classic("wrap-"+side,'<p><img align="'+side+'" recindex="00001"/>'+
    "春夏秋冬，风吹过山林。".repeat(30)+'</p><br clear="all"/><p>插图之后</p>');
const floatLeft=bounds(wrap("left"),true), floatRight=bounds(wrap("right"),true);
assert(floatLeft.offset < -100 && floatRight.offset > 100 && floatLeft.width===floatRight.width,
       "floating image alignment or size incorrect");
const refs='<p>正文<sup><a filepos="0000000000">[1]</a></sup></p><mbp:pagebreak/>';
const target=Buffer.byteLength("<html><body><div>"+refs);
const ref=refs.replace("0000000000",String(target).padStart(10,"0"));
classic("notes",ref+'<p><a filepos="0000000017">[1]</a>脚注内容。</p>');
assert.match(report,/MOBI previews=1 returns=1/);
classic("ordinary-link",ref+'<p>这是普通章节。</p>');
assert.match(report,/MOBI previews=0/);
const list=(start:number,value:number)=>'<ol start="'+start+'"><li><p><a filepos="0">章节</a></p></li>'+
    '<li value="'+value+'">第二项<ul><li>子项</li></ul></li><li>末项</li></ol>';
const numbered=classic("numbered",list(3,7));
assert(!numbered.equals(classic("start",list(5,7))),"ol start ignored");
assert(!numbered.equals(classic("value",list(3,9))),"li value ignored");
assert(classic("consecutive-breaks","<mbp:pagebreak/><mbp:pagebreak/><p>正文</p>").equals(
    classic("no-break","<p>正文</p>")),"blank opening page");
const note=(tag:string,text:string)=>'<p>正文<'+tag+'>'+text+'</'+tag+'>后文</p>';
const raised=classic("sup",note("sup","1"));
assert(!raised.equals(classic("sub",note("sub","1"))),"script positions collapsed");
assert(raised.equals(classic("nested-sup",note("sup",'<small><font size="1">1</font></small>'))),
       "nested note was scaled multiple times");
const label=classic("chapter",'<p width="0pt" align="justify">'+chapterLabel+'</p>');
assert(label.equals(classic("heading","<h2>"+chapterLabel+"</h2>")),"lost chapter title");
const prose="第一章 讲述了春天的故事。";
assert(classic("sentence","<p>"+prose+"</p>").equals(classic("ordinary",'<p class="body">'+prose+'</p>')),
       "mistook a sentence for a chapter title");
const figureSize=(id:string,attr:string)=>bounds(classic(id,'<p><img recindex="00001" '+attr+'/></p>'),true);
const natural=figureSize("natural","");
const pair=bounds(classic("image-row",'<p><img recindex="00001"/><img recindex="00001"/></p>'),true);
assert(Math.abs(pair.offset)<4 && Math.abs(pair.width-natural.width*2)<5,"image row overlaps or is off center");
const scaled=figureSize("scaled",'width="96px" height="84px"');
assert(Math.abs(scaled.width/natural.width-84/128)<0.03 && Math.abs(scaled.width-scaled.height)<3,
       "legacy image dimensions or aspect ratio ignored");
const opening='<p><img recindex="00001" width="96px"/></p>';
const coverWidth=bounds(classic("cover",opening,true),true).width;
const artWidth=bounds(classic("cover",opening,true,2),true).width;
assert(coverWidth>artWidth*2 && Math.abs(artWidth/natural.width-0.75)<0.03,
       "metadata cover replaced or suppressed the opening illustration");
const img='<img src="kindle:embed:0001?mime=image/png"/>';
function figure(id:string,markup:string,css=""){
    return bounds(render(fixture(id,"SimSun",undefined,markup,"img{width:128px;height:128px}"+css),1),true);
}
const center=figure("center","<p>"+img+"</p>");
const right=figure("right","<p>"+img+"</p>","p{text-align:right}");
const icon=figure("icon","<h4><a>"+img+"标题</a></h4>");
console.log({center,right,icon});
assert(Math.abs(center.offset)<3 && Math.abs(center.width-center.height)<3);
assert(right.offset>50 && icon.width<center.width/2);
const svg=fixture("svg","SimSun",undefined,'<p><img src="kindle:flow:0002?mime=image/svg+xml"/></p>',"",
    '<?xml version="1.0"?><svg xmlns="http://www.w3.org/2000/svg" width="120" height="60"><rect width="120" height="60" fill="red"/></svg>');
const vector=bounds(render(svg,1),true);
assert(Math.abs(vector.width/vector.height-2)<0.1 && Math.abs(vector.offset)<3);
const inline=fixture("inline","SimSun",undefined,
    '<p style="text-align:center" aid="first">'+img+'</p><p aid="second" style="text-align:center">'+img+'</p>');
assert(Math.abs(bounds(render(inline,1),true).offset)<3);
const punctuation=fixture("标点测试","SimSun",undefined,
    '<p style="text-align:justify">'+('山间“清风<span>”</span>，月色如水。远处——一叶轻舟……来了！《江南》里的故事。').repeat(26)+'</p>');
render(punctuation,1,true,{SUMATRA_TEST_KF8_BREAKS:"1"});
console.log(report.match(/linebreaks=.*/)?.[0]);
assert.match(report,/linebreaks=[1-9]\d+ violations=0/);
const paperBook=fixture("paper","SimSun",undefined,"<p>"+img+"</p>","","",true);
for(const legacy of [false,true]){
    const whiteCounts=["original","auto","tone"].map(strategy=>{
        const b=legacy?classic("paper-"+strategy,'<p><img recindex="00001"/></p>',false,1,strategy):
            render(paperBook,1,false,{SUMATRA_TEST_EBOOK_IMAGES:strategy,SUMATRA_RENDER_EXIT_AFTER_DUMP:"1"});
        const w=b.readInt32LE(18),h=b.readInt32LE(22),start=b.readUInt32LE(10),stride=(w*3+3)&~3;
        let white=0;
        for(let y=0;y<h;y++) for(let x=0;x<w;x++){
            const p=start+y*stride+x*3;
            if(Math.min(b[p],b[p+1],b[p+2])>230) white++;
        }
        return white;
    });
    console.log(legacy?"MOBI":"KF8","white pixels",whiteCounts);
    assert(whiteCounts[0]>1000 && whiteCounts.slice(1).every(n=>n<whiteCounts[0]/2));
}
const sample=fixture("theme","SimSun",undefined,'<p>春夏秋冬</p>');
for(const theme of ["Light-White","Light-Warm","Dark-Black"]){
    const pixels=render(sample,1,true,{SUMATRA_TEST_KF8_THEME:theme});
    assert.match(report,/dark RenderPage ms=\d+ size=/);
    const bg=pixels[58];
    assert(theme==="Dark-Black"?bg<80:bg>180);
    assert(pixels.subarray(58).some(v=>Math.abs(v-bg)>120),"insufficient text contrast");
    console.log(theme,pixels.subarray(58,61).toString("hex"));
}
for(const book of process.argv.slice(2)){
    const azw=book.toLowerCase().endsWith(".azw3");
    const notes=azw && basename(book).includes("田园诗与狂想曲");
    bounds(render(book,1,azw,notes?{SUMATRA_TEST_KF8_NOTES:"1"}:{}));
    if(notes) assert.match(report,/previews=1 backlinks=1/);
    if(azw && basename(book).includes("跑步革命")){
        // Avoid the reader's per-file preference overriding the test size.
        const fresh=join(dir,"跑步革命.azw3");
        copyFileSync(book,fresh);
        const anchors=[12,20].map(size=>{
            render(fresh,1,true,{SUMATRA_TEST_KF8_FIND:"增加身体柔软度",SUMATRA_TEST_KF8_SIZE:String(size)});
            const anchor=report.match(/found (\d+)\s+chapter=(\d+) anchor=(\d+)/);
            assert(anchor && anchor[1]===anchor[3]);
            console.log(size,anchor[1],anchor[2]);
            return anchor;
        });
        unlinkSync(fresh);
        assert.equal(anchors[0][2],anchors[1][2]);
        assert.notEqual(anchors[0][1],anchors[1][1]);
    }
    // The blackboard for rule 3 is resource 000L (21), with alt="image40".
    // Follow the TOC so a change in page count doesn't invalidate the check.
    if(azw && basename(book).includes("让你少奋斗10年的工作经验")){
        const page=Number(report.match(/target (\d+) 准则3[：:]想方设法进入权力的中心/)?.[1]);
        assert(page>0,"missing rule 3");
        const art=render(book,page,true);
        const width=art.readInt32LE(18),height=art.readInt32LE(22);
        const stride=(width*3+3)&~3, start=art.readUInt32LE(10);
        let dark=0;
        for(let y=0;y<height*0.6;y++) for(let x=0;x<width;x++){
            const p=start+(height-1-y)*stride+x*3;
            if(Math.max(art[p],art[p+1],art[p+2])<130) dark++;
        }
        assert(dark>width*height*0.06,"missing blackboard image40");
    }
}
// In the default layout the heading fits but its paragraph starts on the next page.
const spacer=Math.round(center.h*820/950);
const chapter='<div style="height:'+spacer+'px">start</div><h2>标题</h2><p>开头段落</p>';
function headingAtBreak(size:string){
    const file=fixture("pagination-"+size,"SimSun",undefined,chapter,"h2{color:#ff0000;font-size:"+size+"}");
    const first=bounds(render(file,1));
    assert(first.bottom<first.h/2,"heading stranded at page end");
    const second=render(file,2);
    const title=bounds(second,true);
    assert(bounds(second).bottom>title.bottom+5,"missing paragraph after heading");
    return title;
}
assert.deepEqual(headingAtBreak("250%"),headingAtBreak("1.4em"));
console.log("KF8 layout checks passed");
