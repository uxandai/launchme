#pragma once
// macOS only: the names of the standalone Impeller API that the shared Direct2D port uses
// (src/linux/impeller/kernel.hpp, src/linux/gfx), for the renderer on Metal in this folder. Nothing of
// Impeller itself is here or needed: handles are this renderer's own objects.
#include <cstdint>

typedef struct ImpellerContext_* ImpellerContext;
typedef struct ImpellerTexture_* ImpellerTexture;                       // A retained id<MTLTexture>.
typedef struct ImpellerDisplayList_* ImpellerDisplayList;               // canvas.mm
typedef struct ImpellerDisplayListBuilder_* ImpellerDisplayListBuilder; // canvas.mm
typedef struct ImpellerParagraph_* ImpellerParagraph;                   // typography.mm
typedef struct ImpellerFragmentProgram_* ImpellerFragmentProgram;
typedef struct ImpellerTypographyContext_* ImpellerTypographyContext;

typedef struct ImpellerMatrix { float m[16]; } ImpellerMatrix;

typedef enum ImpellerTileMode {
    kImpellerTileModeClamp,
    kImpellerTileModeRepeat,
    kImpellerTileModeMirror,
    kImpellerTileModeDecal,
} ImpellerTileMode;
typedef enum ImpellerStrokeCap { kImpellerStrokeCapButt, kImpellerStrokeCapRound, kImpellerStrokeCapSquare } ImpellerStrokeCap;
typedef enum ImpellerStrokeJoin { kImpellerStrokeJoinMiter, kImpellerStrokeJoinRound, kImpellerStrokeJoinBevel } ImpellerStrokeJoin;
// The order is this renderer's own (shaders.inc: blend).
typedef enum ImpellerBlendMode {
    kImpellerBlendModeSourceOver,
    kImpellerBlendModeSource,
    kImpellerBlendModeDestinationOver,
    kImpellerBlendModeSourceIn,
    kImpellerBlendModeDestinationIn,
    kImpellerBlendModeSourceOut,
    kImpellerBlendModeDestinationOut,
    kImpellerBlendModeSourceATop,
    kImpellerBlendModeDestinationATop,
    kImpellerBlendModeXor,
    kImpellerBlendModePlus,
    kImpellerBlendModeMultiply,
    kImpellerBlendModeScreen,
    kImpellerBlendModeDarken,
    kImpellerBlendModeLighten,
    kImpellerBlendModeDifference,
} ImpellerBlendMode;
