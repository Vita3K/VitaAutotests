// The functions for the memory of deferred contexts. vitasdk has stubs for them but no prototypes
#pragma once

#include <psp2/gxm.h>

int sceGxmSetDeferredContextVdmBuffer(SceGxmContext *context, void *mem, unsigned int size);
int sceGxmSetDeferredContextVertexBuffer(SceGxmContext *context, void *mem, unsigned int size);
int sceGxmSetDeferredContextFragmentBuffer(SceGxmContext *context, void *mem, unsigned int size);
int sceGxmGetDeferredContextVdmBuffer(const SceGxmContext *context, void **mem);
int sceGxmGetDeferredContextVertexBuffer(const SceGxmContext *context, void **mem);
int sceGxmGetDeferredContextFragmentBuffer(const SceGxmContext *context, void **mem);
