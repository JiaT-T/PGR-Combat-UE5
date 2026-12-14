#pragma once
namespace NanamiContactStudy {
struct FSourceRow { const TCHAR* Action; int32 Skill,Frame,Missile,DirectDamage; float Life; };
inline const FSourceRow Rows[]={
 {TEXT("Attack01"),130801,0,13080103,0,0.800000f},
 {TEXT("Attack01"),130801,3,13080102,130864,0.100000f},
 {TEXT("Attack02"),130802,0,13080204,0,2.000000f},
 {TEXT("Attack02"),130802,4,13080202,130865,0.100000f},
 {TEXT("Attack02"),130802,8,13080203,130865,0.100000f},
 {TEXT("Attack03"),130803,0,13080304,0,3.000000f},
 {TEXT("Attack03"),130803,3,13080302,130866,0.400000f},
 {TEXT("Attack03"),130803,14,13080303,130866,0.200000f},
 {TEXT("Attack03"),130803,27,13080306,0,0.800000f},
 {TEXT("Attack04"),130804,0,13080404,0,1.200000f},
 {TEXT("Attack04"),130804,12,13080414,0,0.150000f},
 {TEXT("Attack04"),130804,14,13080415,0,0.400000f},
 {TEXT("Attack04"),130804,16,13080402,130867,0.200000f},
 {TEXT("Attack04"),130804,20,13080403,130867,0.200000f},
 {TEXT("Attack61"),130853,4,13085308,0,1.500000f},
 {TEXT("Attack61"),130853,5,13085302,130868,0.100000f},
 {TEXT("Attack62"),130854,5,13085411,0,1.500000f},
 {TEXT("Attack62"),130854,6,13085412,0,1.500000f},
 {TEXT("Attack62"),130854,7,13085402,130869,0.100000f},
 {TEXT("Attack62"),130854,18,13085403,130869,0.100000f},
 {TEXT("Attack63"),130855,0,13085510,0,1.500000f},
 {TEXT("Attack63"),130855,2,13085519,0,0.650000f},
 {TEXT("Attack63"),130855,5,13085502,130870,0.500000f},
 {TEXT("Attack63"),130855,15,13085503,130870,0.100000f},
 {TEXT("Attack64"),130856,12,13085602,130871,0.200000f},
 {TEXT("Attack64"),130856,12,13085618,0,0.450000f},
 {TEXT("Attack64"),130856,16,13085610,0,1.500000f},
 {TEXT("Attack64"),130856,18,13085603,130871,0.100000f},
 {TEXT("Attack64"),130856,18,13085613,0,1.500000f},
};
inline bool Accept(FName Action,int64 ActiveInstance,int64 OriginInstance,int32 SourceMissile,float Position,bool ContactConfirmed) { if(!ContactConfirmed||!ActiveInstance||ActiveInstance!=OriginInstance||!FMath::IsFinite(Position))return false; for(const auto& R:Rows)if(Action==R.Action && SourceMissile==R.Missile && R.DirectDamage) { const float T=R.Frame/20.f;return Position+UE_SMALL_NUMBER>=T && Position<T+R.Life; }return false; }
}
