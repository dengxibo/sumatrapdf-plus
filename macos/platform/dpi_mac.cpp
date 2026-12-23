#include "utils/BaseUtil.h"
#include "utils/Dpi.h"

int DpiGetForHwnd(HWND) {
    return 96;
}

int DpiGetForMonitor(HMONITOR) {
    return 96;
}

int DpiGetForMonitorOfHwnd(HWND) {
    return 96;
}

int DpiGet(HWND) {
    return 96;
}

void DpiScale(HWND, int& x, int& y) {
    (void)x;
    (void)y;
}

int DpiScale(HDC, int x) {
    return x;
}

int DpiScale(HWND, int x) {
    return x;
}

void DpiResizeChildren(HWND, int oldDpi, int newDpi) {
    (void)oldDpi;
    (void)newDpi;
}
