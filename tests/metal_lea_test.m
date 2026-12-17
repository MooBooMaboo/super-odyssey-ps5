// Compile LEA variants through the real Maxwell-to-Metal translator.
#import <Metal/Metal.h>
#include <stdio.h>
#include <string.h>
#include "../runtime/nvn/maxwell/shader.h"

static int run_reported_instruction(id<MTLDevice> dev) {
    uint64_t program[] = {0, 0x36d7020000f71112ull, 0xe30000000007000full,
                          0xe2400fffff87000full, 0, 0, 0, 0};
    ShaderKey key = {0};
    ShaderInfo *s = maxwell_translate((const uint8_t *)program, sizeof program, STAGE_COMPUTE, &key);
    if (!s->msl) { fprintf(stderr, "compute translation: %s\n", s->error); maxwell_free(s); return 1; }
    NSString *source = @(s->msl);
    source = [source stringByReplacingOccurrencesOfString:@"uint3 ctaid [[threadgroup_position_in_grid]])"
                                              withString:@"uint3 ctaid [[threadgroup_position_in_grid]], device uint *out [[buffer(0)]])"];
    source = [source stringByReplacingOccurrencesOfString:@"uint r17 = 0;" withString:@"uint r17 = out[0];"];
    source = [source stringByReplacingOccurrencesOfString:@"  return;\n}" withString:@"  out[1] = r18;\n  return;\n}"];
    NSError *err = nil;
    id<MTLLibrary> lib = [dev newLibraryWithSource:source options:nil error:&err];
    id<MTLFunction> fn = [lib newFunctionWithName:@"main0"];
    id<MTLComputePipelineState> pipe = fn ? [dev newComputePipelineStateWithFunction:fn error:&err] : nil;
    if (!pipe) {
        fprintf(stderr, "compute compile: %s\n", err.localizedDescription.UTF8String);
        maxwell_free(s);
        return 1;
    }
    id<MTLBuffer> data = [dev newBufferWithLength:2 * sizeof(uint32_t) options:MTLResourceStorageModeShared];
    id<MTLCommandQueue> queue = [dev newCommandQueue];
    const uint32_t values[] = {0, 1, 0x12345678, 0xffffffff};
    int failures = 0;
    for (size_t i = 0; i < sizeof values / sizeof values[0]; i++) {
        uint32_t *p = data.contents;
        p[0] = values[i]; p[1] = 0;
        id<MTLCommandBuffer> cb = [queue commandBuffer];
        id<MTLComputeCommandEncoder> enc = [cb computeCommandEncoder];
        [enc setComputePipelineState:pipe];
        [enc setBuffer:data offset:0 atIndex:0];
        [enc dispatchThreads:MTLSizeMake(1, 1, 1) threadsPerThreadgroup:MTLSizeMake(1, 1, 1)];
        [enc endEncoding];
        [cb commit]; [cb waitUntilCompleted];
        uint32_t expected = (values[i] << 4) + 15u;
        if (cb.error || p[1] != expected) {
            fprintf(stderr, "LEA input %08x: got %08x, expected %08x%s\n", values[i], p[1], expected,
                    cb.error ? cb.error.localizedDescription.UTF8String : "");
            failures++;
        }
    }
    maxwell_free(s);
    return failures;
}

int main(void) {
    @autoreleasepool {
        id<MTLDevice> dev = MTLCreateSystemDefaultDevice();
        if (!dev) { fprintf(stderr, "No Metal device\n"); return 1; }
        const uint64_t insns[] = {
            0x36d7020000f71112ull,  // reported immediate
            0x5bd0e08000270100ull,  // register, NEG.X.CC
            0x4bd0e08000070100ull,  // constant buffer, NEG.X.CC
            0x5bd8e08010270100ull,  // HI register, NEG.X.CC
            0x1b08e08000070100ull,  // HI constant buffer, NEG.X.CC
        };
        int failures = run_reported_instruction(dev);
        for (size_t i = 0; i < sizeof insns / sizeof insns[0]; i++) {
            uint64_t program[24] = {0};
            uint32_t omap = 0xf;
            memcpy((uint8_t *)program + 0x78, &omap, sizeof omap);
            program[16] = 0x001f8000fc0007e0ull;
            program[17] = insns[i];
            program[18] = 0xe30000000007000full;
            program[19] = 0xe2400fffff87000full;
            ShaderKey key = {0};
            ShaderInfo *s = maxwell_translate((const uint8_t *)program, sizeof program, STAGE_FRAGMENT, &key);
            if (!s->msl) {
                fprintf(stderr, "%016llx: translation failed: %s\n", insns[i], s->error);
                failures++;
            } else {
                NSError *err = nil;
                id<MTLLibrary> lib = [dev newLibraryWithSource:@(s->msl) options:nil error:&err];
                if (!lib || ![lib newFunctionWithName:@"main0"]) {
                    fprintf(stderr, "%016llx: Metal compile failed: %s\n", insns[i], err.localizedDescription.UTF8String);
                    failures++;
                }
            }
            maxwell_free(s);
        }
        printf("Metal LEA: %zu cases, %d failures\n", sizeof insns / sizeof insns[0], failures);
        return failures ? 1 : 0;
    }
}
