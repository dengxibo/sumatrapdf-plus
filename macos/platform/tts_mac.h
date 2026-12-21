#pragma once

typedef void (*MacTtsEventFn)(int event, int arg0, int arg1);

void MacTtsSetEventHandler(MacTtsEventFn fn);
int MacTtsStart(const char* text, const char* voice, float rate, int preferEdge);
int MacTtsPause(void);
int MacTtsResume(void);
int MacTtsStop(void);
int MacTtsState(void);
char* MacTtsVoicesJson(void);
