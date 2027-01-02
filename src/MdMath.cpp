/* Copyright 2026 the SumatraPDF project authors (see AUTHORS file).
   License: GPLv3 */

#include "utils/BaseUtil.h"

#include "MdMath.h"

struct MdMathParser {
    const char* s = nullptr;
    int n = 0;
    int i = 0;
    bool display = false;
    StrBuilder out;

    char Peek() const { return i < n ? s[i] : 0; }
    char Get() { return i < n ? s[i++] : 0; }
    void SkipSpace() {
        while (i < n && (s[i] == ' ' || s[i] == '\t' || s[i] == '\n' || s[i] == '\r')) {
            i++;
        }
    }
};

static void MdMathAppendEscaped(StrBuilder& out, const char* s, int n) {
    for (int i = 0; i < n; i++) {
        char c = s[i];
        if (c == '&') {
            out.Append("&amp;");
        } else if (c == '<') {
            out.Append("&lt;");
        } else if (c == '>') {
            out.Append("&gt;");
        } else {
            out.AppendChar(c);
        }
    }
}

static bool MdMathIsLetter(char c) {
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z');
}

static bool MdMathIsDigit(char c) {
    return c >= '0' && c <= '9';
}

static const char* MdMathSymbol(const char* name) {
    struct Pair {
        const char* name;
        const char* html;
    };
    static const Pair kSymbols[] = {
        {"alpha", "α"},      {"beta", "β"},      {"gamma", "γ"},      {"delta", "δ"},     {"epsilon", "ε"},
        {"varepsilon", "ε"}, {"zeta", "ζ"},      {"eta", "η"},        {"theta", "θ"},     {"vartheta", "ϑ"},
        {"iota", "ι"},       {"kappa", "κ"},     {"lambda", "λ"},     {"mu", "μ"},        {"nu", "ν"},
        {"xi", "ξ"},         {"pi", "π"},        {"rho", "ρ"},        {"sigma", "σ"},     {"tau", "τ"},
        {"upsilon", "υ"},    {"phi", "φ"},       {"varphi", "φ"},     {"chi", "χ"},       {"psi", "ψ"},
        {"omega", "ω"},      {"Gamma", "Γ"},     {"Delta", "Δ"},      {"Theta", "Θ"},     {"Lambda", "Λ"},
        {"Xi", "Ξ"},         {"Pi", "Π"},        {"Sigma", "Σ"},      {"Phi", "Φ"},       {"Psi", "Ψ"},
        {"Omega", "Ω"},      {"infty", "∞"},     {"partial", "∂"},    {"nabla", "∇"},     {"cdot", "⋅"},
        {"times", "×"},      {"div", "÷"},       {"pm", "±"},         {"mp", "∓"},        {"leq", "≤"},
        {"le", "≤"},         {"geq", "≥"},       {"ge", "≥"},         {"neq", "≠"},       {"ne", "≠"},
        {"approx", "≈"},     {"equiv", "≡"},     {"sim", "∼"},        {"propto", "∝"},    {"to", "→"},
        {"rightarrow", "→"}, {"leftarrow", "←"}, {"Rightarrow", "⇒"}, {"Leftarrow", "⇐"}, {"leftrightarrow", "↔"},
        {"mapsto", "↦"},     {"in", "∈"},        {"notin", "∉"},      {"subset", "⊂"},    {"subseteq", "⊆"},
        {"supset", "⊃"},     {"cup", "∪"},       {"cap", "∩"},        {"emptyset", "∅"},  {"forall", "∀"},
        {"exists", "∃"},     {"neg", "¬"},       {"land", "∧"},       {"lor", "∨"},       {"oplus", "⊕"},
        {"otimes", "⊗"},     {"ldots", "…"},     {"cdots", "⋯"},      {"dots", "…"},      {"prime", "′"},
        {"circ", "∘"},       {"bullet", "•"},    {"star", "⋆"},       {"ast", "∗"},       {"langle", "⟨"},
        {"rangle", "⟩"},     {"lvert", "|"},     {"rvert", "|"},      {"vert", "|"},      {"Vert", "‖"},
        {"{", "{"},          {"}", "}"},         {"%", "%"},          {"&", "&amp;"},     {"_", "_"},
        {"#", "#"},          {"$", "$"},         {" ", " "},          {",", " "},         {";", " "},
        {"!", ""},           {"quad", "  "},     {"qquad", "    "},
    };
    for (const Pair& p : kSymbols) {
        if (str::Eq(p.name, name)) {
            return p.html;
        }
    }
    return nullptr;
}

static const char* MdMathBigOp(const char* name) {
    if (str::Eq(name, "sum")) {
        return "∑";
    }
    if (str::Eq(name, "prod")) {
        return "∏";
    }
    if (str::Eq(name, "int")) {
        return "∫";
    }
    if (str::Eq(name, "iint")) {
        return "∬";
    }
    if (str::Eq(name, "oint")) {
        return "∮";
    }
    if (str::Eq(name, "lim")) {
        return "lim";
    }
    if (str::Eq(name, "max")) {
        return "max";
    }
    if (str::Eq(name, "min")) {
        return "min";
    }
    if (str::Eq(name, "log")) {
        return "log";
    }
    if (str::Eq(name, "ln")) {
        return "ln";
    }
    if (str::Eq(name, "sin")) {
        return "sin";
    }
    if (str::Eq(name, "cos")) {
        return "cos";
    }
    if (str::Eq(name, "tan")) {
        return "tan";
    }
    if (str::Eq(name, "exp")) {
        return "exp";
    }
    return nullptr;
}

static void MdMathParseExpr(MdMathParser& p, char stop);
static void MdMathEmitAtomHtml(MdMathParser& p, StrBuilder& dst);

static void MdMathReadRawGroup(MdMathParser& p, StrBuilder& raw) {
    p.SkipSpace();
    if (p.Peek() != '{') {
        if (p.Peek() == '\\') {
            raw.AppendChar(p.Get());
            if (MdMathIsLetter(p.Peek())) {
                while (MdMathIsLetter(p.Peek())) {
                    raw.AppendChar(p.Get());
                }
            } else if (p.Peek()) {
                raw.AppendChar(p.Get());
            }
            return;
        }
        if (p.Peek()) {
            raw.AppendChar(p.Get());
        }
        return;
    }
    p.Get();
    int depth = 1;
    while (p.i < p.n && depth > 0) {
        char c = p.Get();
        if (c == '{') {
            depth++;
            raw.AppendChar(c);
        } else if (c == '}') {
            depth--;
            if (depth > 0) {
                raw.AppendChar(c);
            }
        } else {
            raw.AppendChar(c);
        }
    }
}

static void MdMathAppendInner(StrBuilder& dst, const char* latex, int n, bool display) {
    if (!latex || n <= 0) {
        return;
    }
    MdMathParser sub;
    sub.s = latex;
    sub.n = n;
    sub.display = display;
    MdMathParseExpr(sub, 0);
    if (sub.out.LendData()) {
        dst.Append(sub.out);
    } else {
        MdMathAppendEscaped(dst, latex, n);
    }
}

static void MdMathEmitScripts(MdMathParser& p, StrBuilder& dst) {
    while (p.Peek() == '^' || p.Peek() == '_') {
        char kind = p.Get();
        StrBuilder raw;
        MdMathReadRawGroup(p, raw);
        dst.Append(kind == '^' ? "<sup>" : "<sub>");
        MdMathAppendInner(dst, raw.LendData() ? raw.LendData() : "", raw.Size(), false);
        dst.Append(kind == '^' ? "</sup>" : "</sub>");
    }
}

static void MdMathEmitAtomHtml(MdMathParser& p, StrBuilder& dst) {
    p.SkipSpace();
    char c = p.Peek();
    if (!c || c == '}' || c == '&') {
        return;
    }
    if (c == '{') {
        p.Get();
        MdMathParser sub = p;
        sub.out.Reset();
        MdMathParseExpr(sub, '}');
        p.i = sub.i;
        if (p.Peek() == '}') {
            p.Get();
        }
        dst.Append(sub.out.LendData() ? sub.out.LendData() : "");
        MdMathEmitScripts(p, dst);
        return;
    }
    if (c == '\\') {
        p.Get();
        char name[64];
        int nlen = 0;
        if (MdMathIsLetter(p.Peek())) {
            while (MdMathIsLetter(p.Peek()) && nlen < 62) {
                name[nlen++] = p.Get();
            }
        } else if (p.Peek()) {
            name[nlen++] = p.Get();
        }
        name[nlen] = 0;
        if (str::Eq(name, "frac") || str::Eq(name, "dfrac") || str::Eq(name, "tfrac")) {
            StrBuilder num;
            StrBuilder den;
            MdMathReadRawGroup(p, num);
            MdMathReadRawGroup(p, den);
            if (p.display) {
                dst.Append("<table class=\"md-frac\"><tr><td class=\"md-num\">");
                MdMathAppendInner(dst, num.LendData() ? num.LendData() : "", num.Size(), false);
                dst.Append("</td></tr><tr><td class=\"md-den\">");
                MdMathAppendInner(dst, den.LendData() ? den.LendData() : "", den.Size(), false);
                dst.Append("</td></tr></table>");
            } else {
                dst.Append("<span class=\"md-op\">(</span>");
                MdMathAppendInner(dst, num.LendData() ? num.LendData() : "", num.Size(), false);
                dst.Append("<span class=\"md-op\">)/(</span>");
                MdMathAppendInner(dst, den.LendData() ? den.LendData() : "", den.Size(), false);
                dst.Append("<span class=\"md-op\">)</span>");
            }
            MdMathEmitScripts(p, dst);
            return;
        }
        if (str::Eq(name, "sqrt")) {
            StrBuilder raw;
            MdMathReadRawGroup(p, raw);
            dst.Append("<span class=\"md-op\">√</span><span class=\"md-sqrt\">");
            MdMathAppendInner(dst, raw.LendData() ? raw.LendData() : "", raw.Size(), false);
            dst.Append("</span>");
            MdMathEmitScripts(p, dst);
            return;
        }
        if (str::Eq(name, "text") || str::Eq(name, "mathrm") || str::Eq(name, "mathbf") || str::Eq(name, "mathit") ||
            str::Eq(name, "operatorname")) {
            StrBuilder raw;
            MdMathReadRawGroup(p, raw);
            const char* tag = str::Eq(name, "mathbf") ? "b" : (str::Eq(name, "mathit") ? "i" : "span");
            dst.AppendFmt("<%s class=\"md-text\">", tag);
            MdMathAppendEscaped(dst, raw.LendData() ? raw.LendData() : "", raw.Size());
            dst.AppendFmt("</%s>", tag);
            MdMathEmitScripts(p, dst);
            return;
        }
        if (str::Eq(name, "left") || str::Eq(name, "right")) {
            p.SkipSpace();
            if (p.Peek() == '\\') {
                p.Get();
                char dname[16];
                int dlen = 0;
                if (MdMathIsLetter(p.Peek())) {
                    while (MdMathIsLetter(p.Peek()) && dlen < 14) {
                        dname[dlen++] = p.Get();
                    }
                } else if (p.Peek()) {
                    dname[dlen++] = p.Get();
                }
                dname[dlen] = 0;
                const char* sym = MdMathSymbol(dname);
                dst.Append("<span class=\"md-op\">");
                dst.Append(sym ? sym : dname);
                dst.Append("</span>");
            } else if (p.Peek() && p.Peek() != '.') {
                dst.Append("<span class=\"md-op\">");
                MdMathAppendEscaped(dst, p.s + p.i, 1);
                p.Get();
                dst.Append("</span>");
            } else if (p.Peek() == '.') {
                p.Get();
            }
            return;
        }
        if (str::Eq(name, "overline") || str::Eq(name, "bar") || str::Eq(name, "hat") || str::Eq(name, "vec") ||
            str::Eq(name, "tilde")) {
            StrBuilder raw;
            MdMathReadRawGroup(p, raw);
            dst.Append("<span class=\"md-accent\">");
            MdMathAppendInner(dst, raw.LendData() ? raw.LendData() : "", raw.Size(), false);
            if (str::Eq(name, "hat")) {
                dst.Append("<sup>^</sup>");
            } else if (str::Eq(name, "vec")) {
                dst.Append("<sup>→</sup>");
            } else if (str::Eq(name, "tilde")) {
                dst.Append("<sup>~</sup>");
            } else {
                dst.Append("<span class=\"md-over\">¯</span>");
            }
            dst.Append("</span>");
            MdMathEmitScripts(p, dst);
            return;
        }
        const char* big = MdMathBigOp(name);
        if (big) {
            dst.Append("<span class=\"md-op md-big\">");
            dst.Append(big);
            dst.Append("</span>");
            MdMathEmitScripts(p, dst);
            return;
        }
        const char* sym = MdMathSymbol(name);
        if (sym) {
            dst.Append("<span class=\"md-op\">");
            dst.Append(sym);
            dst.Append("</span>");
            MdMathEmitScripts(p, dst);
            return;
        }
        if (str::Eq(name, "\\")) {
            dst.Append(p.display ? "<br>" : " ");
            return;
        }
        dst.Append("<span class=\"md-op\">");
        MdMathAppendEscaped(dst, name, nlen);
        dst.Append("</span>");
        MdMathEmitScripts(p, dst);
        return;
    }
    if (MdMathIsDigit(c) || (c == '.' && p.i + 1 < p.n && MdMathIsDigit(p.s[p.i + 1]))) {
        int start = p.i;
        while (MdMathIsDigit(p.Peek()) || p.Peek() == '.') {
            p.Get();
        }
        dst.Append("<span class=\"md-num\">");
        dst.Append(p.s + start, p.i - start);
        dst.Append("</span>");
        MdMathEmitScripts(p, dst);
        return;
    }
    if (MdMathIsLetter(c)) {
        dst.Append("<i>");
        MdMathAppendEscaped(dst, p.s + p.i, 1);
        p.Get();
        dst.Append("</i>");
        MdMathEmitScripts(p, dst);
        return;
    }
    if (c == '^' || c == '_') {
        MdMathEmitScripts(p, dst);
        return;
    }
    dst.Append("<span class=\"md-op\">");
    if (c == '<') {
        dst.Append("&lt;");
    } else if (c == '>') {
        dst.Append("&gt;");
    } else if (c == '&') {
        dst.Append("&amp;");
    } else {
        dst.AppendChar(c);
    }
    dst.Append("</span>");
    p.Get();
}

static void MdMathParseExpr(MdMathParser& p, char stop) {
    while (p.i < p.n) {
        p.SkipSpace();
        char c = p.Peek();
        if (!c || c == stop || c == '}') {
            break;
        }
        int before = p.i;
        MdMathEmitAtomHtml(p, p.out);
        if (p.i == before) {
            p.Get();
        }
    }
}

char* MdMathToHtml(const char* latex, bool display) {
    if (str::IsEmpty(latex)) {
        return nullptr;
    }
    MdMathParser p;
    p.s = latex;
    p.n = str::Leni(latex);
    p.display = display;
    MdMathParseExpr(p, 0);
    if (p.out.IsEmpty()) {
        return nullptr;
    }
    StrBuilder wrapped;
    if (display) {
        wrapped.Append("<div class=\"md-math-display\">");
        wrapped.Append(p.out);
        wrapped.Append("</div>");
    } else {
        wrapped.Append("<span class=\"md-math\">");
        wrapped.Append(p.out);
        wrapped.Append("</span>");
    }
    return wrapped.StealData();
}

void MdMathFree(char* html) {
    str::Free(html);
}
