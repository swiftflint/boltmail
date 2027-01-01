// Use the very same trust decision for the published app and the installer.
#include "release_mac.h"
int main(int argc, char **argv) {
    if (argc!=4) return 2;
    return trusted_mac_release(argv[1],argv[2],argv[3]) ? 0 : 1;
}
