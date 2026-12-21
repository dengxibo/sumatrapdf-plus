#pragma once

typedef void (*MacMediaEventFn)(int event, int arg0);

void MacMediaSetEventHandler(MacMediaEventFn fn);
int MacMediaPlay(const char* audioFilePath, int clipBeginMs, int clipEndMs, float rate);
int MacMediaPause(void);
int MacMediaResume(void);
int MacMediaStop(void);
int MacMediaState(void);
