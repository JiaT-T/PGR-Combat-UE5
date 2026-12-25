#include "MaterialExpressionExbBloom.h"
#include "MaterialCompiler.h"

#if WITH_EDITOR
int32 UMaterialExpressionExbBloom::Compile(FMaterialCompiler* Compiler, int32 OutputIndex)
{
    if (!Weight.GetTracedInput().Expression)
    {
        return Compiler->Errorf(TEXT("Exb character bloom requires an explicit material weight"));
    }
    return Compiler->CustomOutput(this, OutputIndex, Weight.Compile(Compiler));
}
#endif
