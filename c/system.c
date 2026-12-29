/* XFont | X F O N T | 2026-12-29
 * @link https://github.com/shezw/XFont | @author shezw | @email hello@shezw.com */
#include "xfont_system.h"
#include <string.h>
#include <stdbool.h>
#include <limits.h>

static XF_SourceStatus open_match(XF_SystemFont *out,const char *path,int index) {
    if (index<0 || index>65535) return XF_SOURCE_UNSUPPORTED;
    FILE *f=fopen(path,"rb");
    if (!f) return XF_SOURCE_IO;
    long n=fseek(f,0,SEEK_END)?-1:ftell(f);
    if (n<=0 || fseek(f,0,SEEK_SET)) { fclose(f); return XF_SOURCE_IO; }
    *out=(XF_SystemFont){f,(uint64_t)n,(uint32_t)index};
    return XF_SOURCE_OK;
}

#ifdef XF_CORETEXT
#include <CoreFoundation/CoreFoundation.h>
#include <CoreText/CoreText.h>

static bool same(CFStringRef a,CFStringRef b) {
    return a && b && CFStringCompare(a,b,kCFCompareCaseInsensitive)==kCFCompareEqualTo;
}

static XF_SourceStatus lookup(XF_SystemFont *out,const char *key,size_t len) {
    CFStringRef name=CFStringCreateWithBytes(NULL,(const UInt8 *)key,(CFIndex)len,
                                            kCFStringEncodingUTF8,false);
    if (!name) return XF_SOURCE_INVALID;
    CTFontRef font=CTFontCreateWithNameAndOptions(name,12,NULL,kCTFontOptionsPreventAutoActivation);
    XF_SourceStatus result=XF_SOURCE_NOT_FOUND;
    if (font) {
        CFStringRef ps=CTFontCopyPostScriptName(font),full=CTFontCopyFullName(font);
        if (same(ps,name) || same(full,name)) {
            CFURLRef url=CTFontCopyAttribute(font,kCTFontURLAttribute);
            if (url && CFGetTypeID(url)==CFURLGetTypeID()) {
                UInt8 path[PATH_MAX];
                CFArrayRef faces=CTFontManagerCreateFontDescriptorsFromURL(url);
                if (faces && CFURLGetFileSystemRepresentation(url,true,path,sizeof path)) {
                    for (CFIndex i=0;i<CFArrayGetCount(faces) && i<=65535;i++) {
                        CTFontDescriptorRef d=CFArrayGetValueAtIndex(faces,i);
                        CFStringRef actual=CTFontDescriptorCopyAttribute(d,kCTFontNameAttribute);
                        bool match=same(ps,actual);
                        if (actual) CFRelease(actual);
                        if (match) {
                            result=open_match(out,(const char *)path,(int)i);
                            break;
                        }
                    }
                }
                if (faces) CFRelease(faces);
            }
            if (url) CFRelease(url);
        }
        if (full) CFRelease(full);
        if (ps) CFRelease(ps);
        CFRelease(font);
    }
    CFRelease(name);
    return result;
}
#elif defined(XF_FONTCONFIG)
#include <fontconfig/fontconfig.h>

static XF_SourceStatus lookup(XF_SystemFont *out,const char *key,size_t len) {
    FcChar8 name[1025];
    memcpy(name,key,len); name[len]=0;
    int chars,wide;
    if (!FcUtf8Len(name,(int)len,&chars,&wide)) return XF_SOURCE_INVALID;
    const char *fields[]={FC_POSTSCRIPT_NAME,FC_FULLNAME};
    XF_SourceStatus result=XF_SOURCE_NOT_FOUND;
    FcObjectSet *params=FcObjectSetBuild(FC_FILE,FC_INDEX,FC_POSTSCRIPT_NAME,FC_FULLNAME,NULL);
    if (!params) return XF_SOURCE_MEMORY;
    for (unsigned i=0;i<2 && result==XF_SOURCE_NOT_FOUND;i++) {
        FcPattern *filter=FcPatternCreate();
        if (!filter || !FcPatternAddString(filter,fields[i],name)) {
            if (filter) FcPatternDestroy(filter);
            result=XF_SOURCE_MEMORY;
            break;
        }
        FcFontSet *faces=FcFontList(NULL,filter,params);
        FcPatternDestroy(filter);
        if (!faces) { result=XF_SOURCE_IO; break; }
        for (int j=0;j<faces->nfont && result==XF_SOURCE_NOT_FOUND;j++) {
            FcPattern *d=faces->fonts[j];
            FcChar8 *actual=NULL,*path=NULL;
            int index=0;
            if (FcPatternGetString(d,fields[i],0,&actual)!=FcResultMatch ||
                FcStrCmpIgnoreCase(name,actual) ||
                FcPatternGetString(d,FC_FILE,0,&path)!=FcResultMatch ||
                FcPatternGetInteger(d,FC_INDEX,0,&index)!=FcResultMatch ||
                index<0 || index>65535) continue;
            result=open_match(out,(const char *)path,index);
        }
        FcFontSetDestroy(faces);
    }
    FcObjectSetDestroy(params);
    return result;
}
#endif

XF_SourceStatus xf_system_open(XF_SystemFont *out,const char *name,size_t bytes) {
    if (!out) return XF_SOURCE_INVALID;
    *out=(XF_SystemFont){0};
    if (!name || !bytes || bytes>1024 || memchr(name,0,bytes)) return XF_SOURCE_INVALID;
    return lookup(out,name,bytes);
}
