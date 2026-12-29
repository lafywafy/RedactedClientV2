#include <Security/Security.h>
#include "credentials.h"

static CFMutableDictionaryRef query(const char *id) {
    CFMutableDictionaryRef q=CFDictionaryCreateMutable(NULL,0,&kCFTypeDictionaryKeyCallBacks,&kCFTypeDictionaryValueCallBacks);
    CFStringRef account=CFStringCreateWithCString(NULL,id,kCFStringEncodingUTF8);
    CFDictionarySetValue(q,kSecClass,kSecClassGenericPassword);
    CFDictionarySetValue(q,kSecAttrService,CFSTR("com.redactedclient.launcher"));
    CFDictionarySetValue(q,kSecAttrAccount,account);
    CFRelease(account);
    return q;
}
bool secret_save(const char *id,const char *value) {
    CFMutableDictionaryRef q=query(id);
    CFDataRef data=CFDataCreate(NULL,(const UInt8 *)value,SDL_strlen(value));
    CFMutableDictionaryRef changes=CFDictionaryCreateMutable(NULL,0,&kCFTypeDictionaryKeyCallBacks,&kCFTypeDictionaryValueCallBacks);
    CFDictionarySetValue(changes,kSecValueData,data);
    OSStatus status=SecItemUpdate(q,changes);
    if(status==errSecItemNotFound) {
        CFDictionarySetValue(q,kSecValueData,data);
        status=SecItemAdd(q,NULL);
    }
    CFRelease(changes); CFRelease(data); CFRelease(q);
    return status==errSecSuccess;
}
char *secret_load(const char *id) {
    CFMutableDictionaryRef q=query(id);
    CFDictionarySetValue(q,kSecReturnData,kCFBooleanTrue);
    CFTypeRef data=NULL;
    char *value=NULL;
    if(SecItemCopyMatching(q,&data)==errSecSuccess) {
        value=SDL_strndup((const char *)CFDataGetBytePtr(data),CFDataGetLength(data));
        CFRelease(data);
    }
    CFRelease(q);
    return value;
}
bool secret_remove(const char *id) {
    CFMutableDictionaryRef q=query(id);
    OSStatus status=SecItemDelete(q);
    CFRelease(q);
    return status==errSecSuccess || status==errSecItemNotFound;
}
