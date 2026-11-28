// Runs the bundled Demucs (htdemucs) network with Core ML. Only the neural core is here; the spectrogram transforms
// and the chunking live in Stems.h. The compiled model sits in the app bundle as Resources/htdemucs.mlmodelc.
#import <CoreML/CoreML.h>
#import <Foundation/Foundation.h>
#include <vector>
#include "StemModel.h"

namespace
{
    MLModel* gModel = nil;
    bool gTried = false;
    std::string gError;

    NSURL* modelUrl()
    {
        NSString* res = [[NSBundle mainBundle] resourcePath];
        if (res != nil)
        {
            NSString* p = [res stringByAppendingPathComponent:@"htdemucs.mlmodelc"];
            if ([[NSFileManager defaultManager] fileExistsAtPath:p]) return [NSURL fileURLWithPath:p];
        }
        return nil;
    }

    bool load()
    {
        if (gTried) return gModel != nil;
        gTried = true;
        NSURL* u = modelUrl();
        if (u == nil) { gError = "The stem separation model is not in this build of the app."; return false; }
        NSError* err = nil;
        MLModelConfiguration* cfg = [[MLModelConfiguration alloc] init];
        cfg.computeUnits = MLComputeUnitsCPUAndGPU;       // the network is float32: keep it off the Neural Engine, which would round it to half precision
        gModel = [[MLModel modelWithContentsOfURL:u configuration:cfg error:&err] retain];   // this file is not compiled with ARC: keep the model past the autorelease pool
        [cfg release];
        if (gModel == nil) gError = std::string ("The stem separation model could not be loaded: ") + (err != nil ? [[err localizedDescription] UTF8String] : "unknown error");
        return gModel != nil;
    }

    MLMultiArray* make (const float* data, NSArray<NSNumber*>* shape, size_t count)
    {
        NSError* err = nil;
        MLMultiArray* a = [[MLMultiArray alloc] initWithShape:shape dataType:MLMultiArrayDataTypeFloat32 error:&err];
        if (a == nil) return nil;
        [a autorelease];
        // our arrays are dense, and so is a freshly allocated one for these shapes unless Core ML pads the last axis: copy by strides
        const int rank = (int) shape.count;
        std::vector<long> dims ((size_t) rank), str ((size_t) rank);
        for (int i = 0; i < rank; ++i) { dims[(size_t) i] = [shape[(NSUInteger) i] longValue]; str[(size_t) i] = [a.strides[(NSUInteger) i] longValue]; }
        float* dst = (float*) a.dataPointer;
        std::vector<long> idx ((size_t) rank, 0);
        for (size_t n = 0; n < count; ++n)
        {
            long off = 0;
            for (int i = 0; i < rank; ++i) off += idx[(size_t) i] * str[(size_t) i];
            dst[off] = data[n];
            for (int i = rank - 1; i >= 0; --i) { if (++idx[(size_t) i] < dims[(size_t) i]) break; idx[(size_t) i] = 0; }
        }
        return a;
    }

    void copyOut (MLMultiArray* a, float* out)
    {
        const int rank = (int) a.shape.count;
        std::vector<long> dims ((size_t) rank), str ((size_t) rank);
        size_t count = 1;
        for (int i = 0; i < rank; ++i) { dims[(size_t) i] = [a.shape[(NSUInteger) i] longValue]; str[(size_t) i] = [a.strides[(NSUInteger) i] longValue]; count *= (size_t) dims[(size_t) i]; }
        const float* src = (const float*) a.dataPointer;
        std::vector<long> idx ((size_t) rank, 0);
        for (size_t n = 0; n < count; ++n)
        {
            long off = 0;
            for (int i = 0; i < rank; ++i) off += idx[(size_t) i] * str[(size_t) i];
            out[n] = src[off];
            for (int i = rank - 1; i >= 0; --i) { if (++idx[(size_t) i] < dims[(size_t) i]) break; idx[(size_t) i] = 0; }
        }
    }
}

namespace StemModel
{
    bool available() { return modelUrl() != nil; }

    bool run (const float* mix, const float* spec, float* freq, float* time, std::string& error)
    {
        @autoreleasepool
        {
            if (! load()) { error = gError; return false; }
            MLMultiArray* m = make (mix, @[ @1, @2, @(SegmentSamples) ], (size_t) 2 * SegmentSamples);
            MLMultiArray* s = make (spec, @[ @1, @4, @(SpecBins), @(SpecFrames) ], (size_t) 4 * SpecBins * SpecFrames);
            if (m == nil || s == nil) { error = "Out of memory for the separation model."; return false; }
            NSError* err = nil;
            MLDictionaryFeatureProvider* in = [[[MLDictionaryFeatureProvider alloc] initWithDictionary:@{ @"mix": [MLFeatureValue featureValueWithMultiArray:m],
                                                                                                           @"spec": [MLFeatureValue featureValueWithMultiArray:s] } error:&err] autorelease];
            id<MLFeatureProvider> out = in != nil ? [gModel predictionFromFeatures:in error:&err] : nil;
            if (out == nil) { error = std::string ("The separation model failed: ") + (err != nil ? [[err localizedDescription] UTF8String] : "unknown error"); return false; }
            MLMultiArray* f = [out featureValueForName:@"freq"].multiArrayValue;
            MLMultiArray* t = [out featureValueForName:@"time"].multiArrayValue;
            if (f == nil || t == nil) { error = "The separation model returned no output."; return false; }
            copyOut (f, freq); copyOut (t, time);
            return true;
        }
    }
}

namespace
{
    MLModel* gPitch = nil; bool gPitchTried = false; std::string gPitchError;
    NSURL* pitchUrl()
    {
        NSString* res = [[NSBundle mainBundle] resourcePath];
        if (res == nil) return nil;
        NSString* p = [res stringByAppendingPathComponent:@"basicpitch.mlmodelc"];
        return [[NSFileManager defaultManager] fileExistsAtPath:p] ? [NSURL fileURLWithPath:p] : nil;
    }
}

namespace StemModel
{
    bool pitchAvailable() { return pitchUrl() != nil; }

    bool pitchRun (const float* audio, float* note, float* onset, std::string& error)
    {
        @autoreleasepool
        {
            if (! gPitchTried)
            {
                gPitchTried = true;
                NSURL* u = pitchUrl();
                if (u == nil) gPitchError = "The note transcription model is not in this build of the app.";
                else
                {
                    NSError* err = nil;
                    MLModelConfiguration* cfg = [[MLModelConfiguration alloc] init];
                    cfg.computeUnits = MLComputeUnitsCPUOnly;
                    gPitch = [[MLModel modelWithContentsOfURL:u configuration:cfg error:&err] retain];
                    [cfg release];
                    if (gPitch == nil) gPitchError = std::string ("The note transcription model could not be loaded: ") + (err != nil ? [[err localizedDescription] UTF8String] : "unknown error");
                }
            }
            if (gPitch == nil) { error = gPitchError; return false; }
            MLMultiArray* a = make (audio, @[ @1, @(PitchWindow), @1 ], (size_t) PitchWindow);
            if (a == nil) { error = "Out of memory for the transcription model."; return false; }
            NSError* err = nil;
            MLDictionaryFeatureProvider* in = [[[MLDictionaryFeatureProvider alloc] initWithDictionary:@{ @"input_2": [MLFeatureValue featureValueWithMultiArray:a] } error:&err] autorelease];
            id<MLFeatureProvider> out = in != nil ? [gPitch predictionFromFeatures:in error:&err] : nil;
            if (out == nil) { error = std::string ("The transcription model failed: ") + (err != nil ? [[err localizedDescription] UTF8String] : "unknown error"); return false; }
            MLMultiArray* n = [out featureValueForName:@"Identity_1"].multiArrayValue;
            MLMultiArray* o = [out featureValueForName:@"Identity_2"].multiArrayValue;
            if (n == nil || o == nil) { error = "The transcription model returned no output."; return false; }
            copyOut (n, note); copyOut (o, onset);
            return true;
        }
    }
}
