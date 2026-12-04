/* SPDX-License-Identifier: MIT */
#pragma once
#include "ZiyiNativeMemoryContract.h"
#include <string.h>
#include <stddef.h>
#ifndef ZIYI_GPU_BUDDY_TEST
#define ZIYI_GPU_BUDDY_TEST 0
#endif
static inline int ziyi_metal_process_allowed(const char *name) {
    if(!name)return 0;
    if(strcmp(name,"backboardd")==0)return 1;
#if ZIYI_GPU_BUDDY_TEST
    return strcmp(name,"GPUBuddy")==0;
#else
    return 0;
#endif
}
/* Derive only our adjacent publication marker from dladdr's own image path.
 * No caller-supplied marker, arbitrary bundle name or traversal is accepted. */
static inline int ziyi_metal_marker_path(const char *image, char *out, size_t cap) {
    static const char legacy[]="NativeAdrenoMetal.bundle";
    static const char prefix[]="NativeAdrenoMetal-g36-";
    static const char executable[]="/NativeAdrenoMetal";
    static const char suffix[]=".bundle";
    static const char marker[]=".publish";
    if(out && cap)out[0]=0;
    if(!image || !out || !cap || image[0]!='/')return 0;
    const size_t n=strlen(image), execLen=sizeof(executable)-1;
    if(n<=execLen || strcmp(image+n-execLen,executable)!=0)return 0;
    const size_t bundleEnd=n-execLen;
    size_t bundleStart=bundleEnd;
    while(bundleStart && image[bundleStart-1]!='/')--bundleStart;
    if(!bundleStart || bundleStart==bundleEnd)return 0;
    /* Printable ASCII path components, with no dot or empty components. */
    size_t component=1;
    for(size_t i=1;i<bundleStart;++i) {
        const unsigned char c=(unsigned char)image[i];
        if(c<' ' || c>126 || c=='\\')return 0;
        if(c=='/') {
            const size_t len=i-component;
            if(!len || (len==1 && image[component]=='.') ||
               (len==2 && image[component]=='.' && image[component+1]=='.'))return 0;
            component=i+1;
        }
    }
    const char *bundle=image+bundleStart;
    const size_t len=bundleEnd-bundleStart;
    int valid=len==sizeof(legacy)-1 && memcmp(bundle,legacy,len)==0;
    if(!valid && len==(sizeof(prefix)-1)+8+(sizeof(suffix)-1) &&
       memcmp(bundle,prefix,sizeof(prefix)-1)==0 &&
       memcmp(bundle+len-(sizeof(suffix)-1),suffix,sizeof(suffix)-1)==0) {
        valid=1;
        for(size_t i=sizeof(prefix)-1;i<(sizeof(prefix)-1)+8;++i) {
            const unsigned char c=(unsigned char)bundle[i];
            if(!((c>='0' && c<='9') || (c>='a' && c<='f')))valid=0;
        }
    }
    if(!valid)return 0;
    const size_t baseEnd=bundleEnd-(sizeof(suffix)-1);
    if(baseEnd>SIZE_MAX-sizeof(marker) || baseEnd+sizeof(marker)>cap)return 0;
    memcpy(out,image,baseEnd);
    memcpy(out+baseEnd,marker,sizeof(marker));
    return 1;
}
