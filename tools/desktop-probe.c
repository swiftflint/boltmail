// Private Xvfb helper for the measurement tools. Sample the client's entire
// process clock without charging the client for collecting measurements.
#define _GNU_SOURCE
#include <X11/Xlib.h>
#include <X11/Xutil.h>
#include <dlfcn.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

static int64_t now_ns(clockid_t clock) {
    struct timespec time;
    if (clock_gettime(clock, &time)) return -1;
    return (int64_t)time.tv_sec*1000000000 + time.tv_nsec;
}

static unsigned pixel(Display *d, Window w, int x, int y) {
    XImage *image = XGetImage(d,w,x,y,1,1,AllPlanes,ZPixmap);
    if (!image) exit(3);
    unsigned value = XGetPixel(image,0,0) & 0xFFFFFF;
    XDestroyImage(image);
    return value;
}

// XTest is only needed for measuring input-to-paint latency.
static void measure(Display *d,Window w,int scale,const char *chord,unsigned before,unsigned after) {
    static int (*press)(Display *,unsigned int,Bool,unsigned long);
    if (!press) {
        void *lib = dlopen("libXtst.so.6",RTLD_NOW|RTLD_LOCAL);
        if (!lib || !(press=dlsym(lib,"XTestFakeKeyEvent"))) exit(4);
    }
    const char *combo=strchr(chord,'+');
    KeyCode key=XKeysymToKeycode(d,XStringToKeysym(combo ? combo+1 : chord));
    KeyCode ctrl=XKeysymToKeycode(d,XStringToKeysym("Control_L"));
    int x=262*scale, y=119*scale;
    unsigned current=pixel(d,w,x,y);
    if (!key || current!=before) { printf("Unexpected initial pixel #%06x\n",current); return; }
    int64_t start=now_ns(CLOCK_MONOTONIC), first=-1, target=-1;
    if (combo) press(d,ctrl,True,0);
    press(d,key,True,0);
    press(d,key,False,0);
    if (combo) press(d,ctrl,False,0);
    XFlush(d);
    for (;;) {
        current=pixel(d,w,x,y);
        int64_t elapsed=now_ns(CLOCK_MONOTONIC)-start;
        if (current!=before && first<0) first=elapsed;
        if (current!=after) target=-1;
        else if (target<0) target=elapsed;
        else if (elapsed-target>=35000000) {
            printf("%.3f %.3f\n",first/1e6,target/1e6);
            return;
        }
        if (elapsed>=1500000000) { printf("Timed out at #%06x\n",current); return; }
        usleep(target<0 ? 150 : 2000);
    }
}

int main(int argc,char **argv) {
    if (argc!=4) return 2;
    Display *d=XOpenDisplay(NULL);
    Window w=strtoul(argv[1],NULL,10);
    int scale=atoi(argv[3]);
    clockid_t clock;
    if (!d || !w || (scale!=1 && scale!=2) || clock_getcpuclockid(atoi(argv[2]),&clock)) return 3;
    char line[128],key[48];
    int x,y;
    unsigned before,after;
    while (fgets(line,sizeof line,stdin)) {
        if (!strcmp(line,"cpu\n"))
            printf("%lld %lld\n",(long long)now_ns(CLOCK_MONOTONIC),(long long)now_ns(clock));
        else if (sscanf(line,"pixel %d %d",&x,&y)==2) printf("%u\n",pixel(d,w,scale*x,scale*y));
        else if (sscanf(line,"key %47s %x %x",key,&before,&after)==3) measure(d,w,scale,key,before,after);
        else return 4;
        fflush(stdout);
    }
    XCloseDisplay(d);
    return 0;
}
