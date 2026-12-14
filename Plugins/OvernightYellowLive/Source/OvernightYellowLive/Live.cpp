#include "Modules/ModuleManager.h"
#include "Interfaces/IPluginManager.h"
#include "Misc/CoreDelegates.h"
#include "Misc/PackageName.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "Engine/GameViewportClient.h"
#include "Engine/TextureRenderTarget2D.h"
#include "Engine/Texture2D.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/Pawn.h"
#include "Camera/PlayerCameraManager.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "ProceduralMeshComponent.h"
#include "TextureResource.h"
#include "GlobalShader.h"
#include "ShaderParameterStruct.h"
#include "RenderGraphUtils.h"
#include "RenderGraphBuilder.h"
#include "RendererInterface.h"
#include "EngineModule.h"
#include "CommonRenderResources.h"
#include "RenderCore.h"
#include "PipelineStateCache.h"
#include "RHIStaticStates.h"
#include "PixelShaderUtils.h"
#include "RenderingThread.h"
class FYLiveVS:public FGlobalShader {
 DECLARE_GLOBAL_SHADER(FYLiveVS);SHADER_USE_PARAMETER_STRUCT(FYLiveVS,FGlobalShader);
 BEGIN_SHADER_PARAMETER_STRUCT(FParameters,)
  SHADER_PARAMETER(FMatrix44f,WorldToClip)
  SHADER_PARAMETER_RDG_BUFFER_SRV(StructuredBuffer<float4>,SrcVerts)
 END_SHADER_PARAMETER_STRUCT()
};
class FYLivePS:public FGlobalShader {
 DECLARE_GLOBAL_SHADER(FYLivePS);SHADER_USE_PARAMETER_STRUCT(FYLivePS,FGlobalShader);
 BEGIN_SHADER_PARAMETER_STRUCT(FParameters,)
  SHADER_PARAMETER(FIntPoint,ViewSize)
  SHADER_PARAMETER(FIntPoint,ViewMin)
  SHADER_PARAMETER_RDG_TEXTURE(Texture2D,RawMap)
  SHADER_PARAMETER_RDG_TEXTURE(Texture2D,CutMap)
  SHADER_PARAMETER_RDG_TEXTURE(Texture2D,OpaqueDepth)
  SHADER_PARAMETER_SAMPLER(SamplerState,ClampSampler)
  SHADER_PARAMETER_SAMPLER(SamplerState,WrapSampler)
 END_SHADER_PARAMETER_STRUCT()
};
class FYCopyPS:public FGlobalShader {
 DECLARE_GLOBAL_SHADER(FYCopyPS);SHADER_USE_PARAMETER_STRUCT(FYCopyPS,FGlobalShader);
 BEGIN_SHADER_PARAMETER_STRUCT(FParameters,)
  SHADER_PARAMETER(FIntPoint,TargetSize)
  SHADER_PARAMETER(FIntPoint,SourceSize)
  SHADER_PARAMETER_RDG_TEXTURE(Texture2D,Resolved)
  RENDER_TARGET_BINDING_SLOTS()
 END_SHADER_PARAMETER_STRUCT()
};
IMPLEMENT_GLOBAL_SHADER(FYLiveVS,"/OvernightYellowLive/Live.usf","LiveVS",SF_Vertex);
IMPLEMENT_GLOBAL_SHADER(FYLivePS,"/OvernightYellowLive/Live.usf","LivePS",SF_Pixel);
IMPLEMENT_GLOBAL_SHADER(FYCopyPS,"/OvernightYellowLive/Live.usf","CopyPS",SF_Pixel);
BEGIN_SHADER_PARAMETER_STRUCT(FYLivePass,)
 SHADER_PARAMETER_STRUCT_INCLUDE(FYLiveVS::FParameters,VS)
 SHADER_PARAMETER_STRUCT_INCLUDE(FYLivePS::FParameters,PS)
 RENDER_TARGET_BINDING_SLOTS()
END_SHADER_PARAMETER_STRUCT()
struct FBatch{TArray<FVector4f> Data;FTextureRHIRef Main,Cut; FTextureRHIRef Target;FIntPoint Extent=FIntPoint::ZeroValue;uint32 Samples=2;};
class FYLive: public IModuleInterface {
 FDelegateHandle Init,Tick,Draw;FBatch Render;TWeakObjectPtr<UProceduralMeshComponent> Proxy;TWeakObjectPtr<UTextureRenderTarget2D> RTarget;TWeakObjectPtr<UMaterialInterface> Mat;TWeakObjectPtr<UMaterialInstanceDynamic> Dyn;TWeakObjectPtr<UTexture2D> Map,Cut;TWeakObjectPtr<APawn> Owner;TWeakObjectPtr<UProceduralMeshComponent> PriorCut,PriorExtra;bool HeldCut=false,HeldExtra=false,Active=false,Primed=false;uint32 Samples=2;
 static bool Source(UProceduralMeshComponent* c,const TCHAR* exact){auto* m=c->GetMaterial(0);for(int i=0;m&&i<4;++i){if(m->GetPathName()==exact)return true;auto* mi=Cast<UMaterialInstance>(m);m=mi?mi->Parent.Get():nullptr;}return false;}
 void Send(FBatch&& data){ENQUEUE_RENDER_COMMAND(OvernightYellowSubmit)([this,b=MoveTemp(data)](FRHICommandListImmediate&)mutable{Render=MoveTemp(b);});}
 void ReleaseSuppressed(){if(PriorCut.IsValid()&&HeldCut)PriorCut->SetRenderInMainPass(true);if(PriorExtra.IsValid()&&HeldExtra)PriorExtra->SetRenderInMainPass(true);PriorCut.Reset();PriorExtra.Reset();HeldCut=HeldExtra=false;}
 void SetInactive(){ReleaseSuppressed();if(Primed&&Proxy.IsValid())Proxy->SetVisibility(false);Primed=false;if(Active){Send(FBatch());Active=false;UE_LOG(LogTemp,Display,TEXT("YELLOW_LIVE_END"));}}
 void Collect(UWorld* world,ELevelTick,float){
  if(!world||!world->IsGameWorld()||!world->GetGameViewport()||!world->GetGameViewport()->Viewport)return;auto* pc=world->GetFirstPlayerController();
  if(!pc||!pc->PlayerCameraManager||!pc->GetPawn()||!pc->GetPawn()->IsLocallyControlled()){SetInactive();return;}
  APawn* pawn=pc->GetPawn();
  const FIntPoint sz=world->GetGameViewport()->Viewport->GetSizeXY();if(sz.X<32||sz.Y<32)return;
  TInlineComponentArray<UProceduralMeshComponent*> cs(pawn);UProceduralMeshComponent* cut=nullptr;UProceduralMeshComponent* extra=nullptr;int32 count=0;
  for(auto* c:cs){if(!IsValid(c)||c==Proxy.Get()||c->bHiddenInGame)continue;
   if(Source(c,TEXT("/Game/Characters/Nanami/Startrail/VFX/Attack31/Native/MI_L11_SawA.MI_L11_SawA"))){cut=c;count++;}
   if(Source(c,TEXT("/Game/Characters/Nanami/Startrail/VFX/Attack31/Native/MI_L30_SawEdge.MI_L30_SawEdge")))extra=c;
  }
  if(count!=1){SetInactive();return;}
  if((PriorCut.IsValid()&&PriorCut.Get()!=cut)||(PriorExtra.IsValid()&&extra&&PriorExtra.Get()!=extra))SetInactive();
  if(!Mat.IsValid() || !Map.IsValid() || !Cut.IsValid()){Mat=LoadObject<UMaterialInterface>(nullptr,TEXT("/Game/OvernightPicture/Yellow/M_ResolvedSlab.M_ResolvedSlab"));Map=LoadObject<UTexture2D>(nullptr,TEXT("/Game/OvernightPicture/Yellow/T_Exact_L11_Main.T_Exact_L11_Main"));Cut=LoadObject<UTexture2D>(nullptr,TEXT("/Game/OvernightPicture/Yellow/T_Exact_L11_Dissolve.T_Exact_L11_Dissolve"));}
  if(!Mat.IsValid()||!Map.IsValid()||!Cut.IsValid()||!Map->GetResource()||!Cut->GetResource()||!Map->GetResource()->TextureRHI||!Cut->GetResource()->TextureRHI){SetInactive();return;}
  if(Owner.Get()!=pawn||!Proxy.IsValid()||!RTarget.IsValid()||RTarget->SizeX!=sz.X||RTarget->SizeY!=sz.Y){
   if(Proxy.IsValid()){Proxy->DestroyComponent();}auto* p=NewObject<UProceduralMeshComponent>(pawn,TEXT("OvernightResolvedGoldSaw"));p->SetCollisionEnabled(ECollisionEnabled::NoCollision);p->SetCastShadow(false);p->SetMobility(EComponentMobility::Movable);pawn->AddInstanceComponent(p);p->RegisterComponent();Proxy=p;Owner=pawn;TArray<FVector> vs={{50,-700,-700},{50,700,-700},{50,700,700},{50,-700,700}};TArray<int32> ix={0,1,2,0,2,3};p->CreateMeshSection(0,vs,ix,{},{},{},{},false);
   auto* rt=NewObject<UTextureRenderTarget2D>(p);rt->ClearColor=FLinearColor(0,0,0,0);rt->bAutoGenerateMips=false;rt->Filter=TF_Nearest;rt->InitCustomFormat(sz.X,sz.Y,PF_FloatRGBA,true);rt->UpdateResourceImmediate(true);RTarget=rt;
   auto* dyn=UMaterialInstanceDynamic::Create(Mat.Get(),p);dyn->SetTextureParameterValue(TEXT("SourceResolved"),rt);p->SetMaterial(0,dyn);Dyn=dyn;
  }
  auto* pr=Proxy.Get();pr->SetTranslucentSortPriority(cut->TranslucencySortPriority);FVector loc=pc->PlayerCameraManager->GetCameraLocation();FRotator rot=pc->PlayerCameraManager->GetCameraRotation();pr->SetWorldLocationAndRotation(loc,rot);
  if(!Primed){RTarget->UpdateResourceImmediate(true);pr->SetVisibility(true);Primed=true;}
  if(!cut->IsVisible()||!cut->GetProcMeshSection(0)||!cut->GetProcMeshSection(0)->ProcIndexBuffer.Num()){
   if(Active){ReleaseSuppressed();Send(FBatch());RTarget->UpdateResourceImmediate(true);Active=false;UE_LOG(LogTemp,Display,TEXT("YELLOW_LIVE_END"));}
   return;
  }
  FBatch b;b.Target=RTarget->GameThread_GetRenderTargetResource()->GetRenderTargetTexture();b.Extent=sz;b.Samples=Samples;b.Main=Map->GetResource()->TextureRHI;b.Cut=Cut->GetResource()->TextureRHI;auto* sec=cut->GetProcMeshSection(0);b.Data.Reserve(sec->ProcIndexBuffer.Num()*3);
  for(auto idx:sec->ProcIndexBuffer){if(!sec->ProcVertexBuffer.IsValidIndex(idx)){SetInactive();return;}auto& v=sec->ProcVertexBuffer[idx];FVector pos=cut->GetComponentTransform().TransformPosition(v.Position);FColor col=v.Color;b.Data.Add(FVector4f(pos.X,pos.Y,pos.Z,1));b.Data.Add(FVector4f(v.UV0.X,v.UV0.Y,0,0));b.Data.Add(FVector4f(col.R/255.f,col.G/255.f,col.B/255.f,v.UV1.X));}
  if(!b.Data.Num()){SetInactive();return;}
  if(!Active)UE_LOG(LogTemp,Display,TEXT("YELLOW_LIVE_BEGIN sort=%d verts=%d screen=%dx%d samples=%d"),pr->TranslucencySortPriority,b.Data.Num()/3,sz.X,sz.Y,Samples);
  if(PriorCut.Get()!=cut){PriorCut=cut;HeldCut=cut->bRenderInMainPass;cut->SetRenderInMainPass(false);}if(extra&&FParse::Param(FCommandLine::Get(),TEXT("YellowMuteDerived"))&&PriorExtra.Get()!=extra){PriorExtra=extra;HeldExtra=extra->bRenderInMainPass;extra->SetRenderInMainPass(false);}pr->SetVisibility(true);Active=true;Send(MoveTemp(b));
 }
 void Pass(FPostOpaqueRenderParameters& p){
  if(!Render.Data.Num()||!Render.Target||!p.GraphBuilder||!p.DepthTexture||!p.ColorTexture)return;auto& G=*p.GraphBuilder;FIntPoint sz=p.ViewportRect.Size();if(sz.X<2||sz.Y<2||p.DepthTexture->Desc.NumSamples!=1)return;
  auto tex=Render.Target;if(!tex.IsValid())return;FRDGTextureRef ext=RegisterExternalTexture(G,tex,TEXT("YellowLive.External"));G.UseInternalAccessMode(ext);
  auto ms=G.CreateTexture(FRDGTextureDesc::Create2D(sz,PF_FloatRGBA,FClearValueBinding::Transparent,TexCreate_RenderTargetable|TexCreate_ShaderResource,1,Render.Samples),TEXT("YellowLive.HdrSamples"));auto res=ms;
  if(Render.Samples>1)res=G.CreateTexture(FRDGTextureDesc::Create2D(sz,PF_FloatRGBA,FClearValueBinding::Transparent,TexCreate_ResolveTargetable|TexCreate_ShaderResource),TEXT("YellowLive.Resolve"));
  auto buf=CreateStructuredBuffer(G,TEXT("YellowLive.WorldMesh"),sizeof(FVector4f),Render.Data.Num(),Render.Data.GetData(),Render.Data.Num()*sizeof(FVector4f));uint32 nt=Render.Data.Num()/9;auto* pp=G.AllocParameters<FYLivePass>();
  pp->VS.SrcVerts=G.CreateSRV(buf);pp->VS.WorldToClip=FMatrix44f(p.ViewMatrix*p.ProjMatrix);
  pp->PS.RawMap=RegisterExternalTexture(G,Render.Main,TEXT("YellowLive.Texture"));pp->PS.CutMap=RegisterExternalTexture(G,Render.Cut,TEXT("YellowLive.Mask"));pp->PS.OpaqueDepth=p.DepthTexture;pp->PS.ViewSize=sz;pp->PS.ViewMin=p.ViewportRect.Min;pp->PS.ClampSampler=TStaticSamplerState<SF_Bilinear,AM_Clamp,AM_Clamp,AM_Clamp>::GetRHI();pp->PS.WrapSampler=TStaticSamplerState<SF_Bilinear,AM_Wrap,AM_Wrap,AM_Wrap>::GetRHI();
  pp->RenderTargets[0]=Render.Samples>1?FRenderTargetBinding(ms,res,ERenderTargetLoadAction::EClear):FRenderTargetBinding(ms,ERenderTargetLoadAction::EClear);
  auto* sm=GetGlobalShaderMap(GMaxRHIFeatureLevel);TShaderMapRef<FYLiveVS> vs(sm);TShaderMapRef<FYLivePS> fs(sm);
  G.AddPass(RDG_EVENT_NAME("YellowLive.Saw"),pp,ERDGPassFlags::Raster|ERDGPassFlags::NeverCull,[pp,vs,fs,sz,nt](FRHICommandList& cmd){
   FGraphicsPipelineStateInitializer i;cmd.ApplyCachedRenderTargets(i);i.PrimitiveType=PT_TriangleList;i.BlendState=TStaticBlendState<CW_RGBA,BO_Add,BF_SourceAlpha,BF_InverseSourceAlpha,BO_Add,BF_One,BF_InverseSourceAlpha>::GetRHI();i.RasterizerState=TStaticRasterizerState<FM_Solid,CM_None>::GetRHI();i.DepthStencilState=TStaticDepthStencilState<false,CF_Always>::GetRHI();i.BoundShaderState.VertexDeclarationRHI=GEmptyVertexDeclaration.VertexDeclarationRHI;i.BoundShaderState.VertexShaderRHI=vs.GetVertexShader();i.BoundShaderState.PixelShaderRHI=fs.GetPixelShader();SetGraphicsPipelineState(cmd,i,0);cmd.SetViewport(0,0,0,sz.X,sz.Y,1);cmd.SetScissorRect(false,0,0,sz.X,sz.Y);SetShaderParameters(cmd,vs,vs.GetVertexShader(),pp->VS);SetShaderParameters(cmd,fs,fs.GetPixelShader(),pp->PS);cmd.DrawPrimitive(0,nt,1);});
  auto* cp=G.AllocParameters<FYCopyPS::FParameters>();cp->SourceSize=sz;cp->TargetSize=Render.Extent;cp->Resolved=res;cp->RenderTargets[0]=FRenderTargetBinding(ext,ERenderTargetLoadAction::ENoAction);TShaderMapRef<FYCopyPS> cpShader(sm);FPixelShaderUtils::AddFullscreenPass(G,sm,RDG_EVENT_NAME("YellowLive.RestoreSourceY"),cpShader,cp,FIntRect(FIntPoint::ZeroValue,Render.Extent));G.UseExternalAccessMode(ext,ERHIAccess::SRVMask);
 }
public:
 void StartupModule() override {auto plugin=IPluginManager::Get().FindPlugin(TEXT("OvernightYellowLive"));AddShaderSourceDirectoryMapping(TEXT("/OvernightYellowLive"),plugin->GetBaseDir()/TEXT("Shaders"));if(!FParse::Param(FCommandLine::Get(),TEXT("YellowSourceCoverage")))return;Samples=FParse::Param(FCommandLine::Get(),TEXT("YellowSingleSample"))?1:2;Init=FCoreDelegates::GetOnPostEngineInit().AddLambda([this](){
  if (GUsingNullRHI || !FPackageName::DoesPackageExist(TEXT("/Game/OvernightPicture/Yellow/M_ResolvedSlab"))
      || !FPackageName::DoesPackageExist(TEXT("/Game/OvernightPicture/Yellow/T_Exact_L11_Main"))
      || !FPackageName::DoesPackageExist(TEXT("/Game/OvernightPicture/Yellow/T_Exact_L11_Dissolve"))) return;
  Tick=FWorldDelegates::OnWorldPostActorTick.AddRaw(this,&FYLive::Collect);Draw=GetRendererModule().RegisterPostOpaqueRenderDelegate(FPostOpaqueRenderDelegate::CreateRaw(this,&FYLive::Pass));});}
 void ShutdownModule() override {if(Init.IsValid())FCoreDelegates::GetOnPostEngineInit().Remove(Init);if(Tick.IsValid())FWorldDelegates::OnWorldPostActorTick.Remove(Tick);if(Draw.IsValid()&&FModuleManager::Get().IsModuleLoaded(TEXT("Renderer")))GetRendererModule().RemovePostOpaqueRenderDelegate(Draw);if(Draw.IsValid())FlushRenderingCommands();}
};
IMPLEMENT_MODULE(FYLive,OvernightYellowLive)
