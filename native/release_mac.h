#pragma once
#include "bridge.h"
#include <CoreFoundation/CoreFoundation.h>
#include <Security/Security.h>

static bool mac_field(CFDictionaryRef fields, CFStringRef name, CFStringRef value) {
    CFTypeRef actual=CFDictionaryGetValue(fields,name);
    return value && actual && CFGetTypeID(actual)==CFStringGetTypeID() && CFEqual(actual,value);
}

// Use the signed Team ID only after checking Apple's Developer ID Application
// chain, nested code, sealed resources and the app's own bundle metadata.
static CFStringRef copy_mac_release_team(const char *path, SecRequirementRef requirement,
                                         const char *version) {
    CFURLRef url=CFURLCreateFromFileSystemRepresentation(NULL,(Bytes)path,(CFIndex)strlen(path),true);
    SecStaticCodeRef code=NULL;
    CFDictionaryRef info=NULL;
    CFStringRef result=NULL;
    SecCSFlags flags=kSecCSCheckAllArchitectures|kSecCSCheckNestedCode|kSecCSStrictValidate;
    if (url && !SecStaticCodeCreateWithPath(url,kSecCSDefaultFlags,&code) && code &&
        !SecStaticCodeCheckValidity(code,flags,requirement) &&
        !SecCodeCopySigningInformation(code,kSecCSSigningInformation,&info) && info) {
        CFDictionaryRef plist=CFDictionaryGetValue(info,kSecCodeInfoPList);
        CFStringRef team=CFDictionaryGetValue(info,kSecCodeInfoTeamIdentifier);
        CFStringRef identity=CFSTR("com.boltmail.desktop");
        CFStringRef expected=version ? CFStringCreateWithCString(NULL,version,kCFStringEncodingASCII) : NULL;
        if (team && CFGetTypeID(team)==CFStringGetTypeID() && CFStringGetLength(team)>0 &&
            plist && CFGetTypeID(plist)==CFDictionaryGetTypeID() &&
            mac_field(info,kSecCodeInfoIdentifier,identity) &&
            mac_field(plist,CFSTR("CFBundleIdentifier"),identity) &&
            mac_field(plist,CFSTR("CFBundleExecutable"),CFSTR("boltmail")) &&
            (!version || mac_field(plist,CFSTR("CFBundleShortVersionString"),expected)))
            result=CFRetain(team);
        if (expected) CFRelease(expected);
    }
    if (info) CFRelease(info);
    if (code) CFRelease(code);
    if (url) CFRelease(url);
    return result;
}

// The signed update manifest authenticates the exact ZIP. Also require the
// installed publisher, allowing that team to renew its Developer ID certificate.
static bool trusted_mac_release(const char *installed, const char *candidate, const char *version) {
    SecRequirementRef requirement=NULL;
    CFStringRef rule=CFSTR("anchor apple generic and "
        "certificate 1[field.1.2.840.113635.100.6.2.6] exists and "
        "certificate leaf[field.1.2.840.113635.100.6.1.13] exists");
    if (!version || !*version ||
        SecRequirementCreateWithString(rule,kSecCSDefaultFlags,&requirement) || !requirement) return false;
    CFStringRef current=copy_mac_release_team(installed,requirement,NULL);
    CFStringRef next=current ? copy_mac_release_team(candidate,requirement,version) : NULL;
    bool ok=current && next && CFEqual(current,next);
    if (next) CFRelease(next);
    if (current) CFRelease(current);
    CFRelease(requirement);
    return ok;
}
