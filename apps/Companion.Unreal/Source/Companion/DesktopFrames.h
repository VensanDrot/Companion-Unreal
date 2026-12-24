#pragma once
#include "RHIGPUReadback.h"
#include "RHICommandList.h"
#include "RenderingThread.h"

// Render thread owns the staging textures. The game thread only consumes
// completed CPU buffers, so it never waits on a fence during normal play.
struct FDesktopFrames {
    enum EState { Idle, Copying, Ready, Reading };
    struct FSlot {
        TUniquePtr<FRHIGPUTextureReadback> Readback;
        TAtomic<int32> State{Idle};
        int Width=0;
        uint64 Sequence=0;
        TArray<FColor> Pixels;
    };
    // Unreal stores inverse opacity. Convert four BGRA pixels at a time
    // directly into the layered window DIB. Windows x64 guarantees SSE2.
    static void Composite(FColor* Out,const FColor* In,int Count) {
        const auto Mask=_mm_set1_epi32(0xff000000);
        const auto Zero=_mm_setzero_si128();
        const auto One=_mm_set1_epi16(1);
        int I=0;
        for(;I+4<=Count;I+=4) {
            auto C=_mm_xor_si128(_mm_loadu_si128(reinterpret_cast<const __m128i*>(In+I)),Mask);
            auto A=_mm_and_si128(C,Mask);
            auto Scale=[](__m128i X,__m128i Unit) {
                auto Alpha=_mm_shufflehi_epi16(_mm_shufflelo_epi16(X,255),255);
                return _mm_srli_epi16(_mm_mullo_epi16(X,_mm_add_epi16(Alpha,Unit)),8);
            };
            auto B=_mm_packus_epi16(Scale(_mm_unpacklo_epi8(C,Zero),One),Scale(_mm_unpackhi_epi8(C,Zero),One));
            _mm_storeu_si128(reinterpret_cast<__m128i*>(Out+I),_mm_or_si128(A,_mm_andnot_si128(Mask,B)));
        }
        for(;I<Count;++I) {
            FColor C=In[I];
            C.A=255-C.A;
            C.R=C.R*(C.A+1)>>8;
            C.G=C.G*(C.A+1)>>8;
            C.B=C.B*(C.A+1)>>8;
            Out[I]=C;
        }
    }
    FSlot Slots[4];
    uint64 Serial=0;
    void Pump(FTextureRenderTargetResource* Resource,int Size) {
        ENQUEUE_RENDER_COMMAND(CompanionReadback)([this,Resource,Size](FRHICommandListImmediate& Cmd) {
            FSlot* FreeSlot=nullptr;
            for(auto& S:Slots) {
                if(S.State.Load()==Idle) FreeSlot=&S;
                if(S.State.Load()!=Copying || !S.Readback->IsReady()) continue;
                int Pitch=0;
                const auto* Base=static_cast<const FColor*>(S.Readback->Lock(Pitch));
                if(Base && Pitch>=S.Width && S.Width==Size) {
                    S.Pixels.SetNumUninitialized(Size*Size);
                    for(int Y=0;Y<Size;++Y)
                        FMemory::Memcpy(S.Pixels.GetData()+Y*Size,Base+Y*Pitch,Size*sizeof(FColor));
                    S.Readback->Unlock();
                    S.State.Store(Ready);
                } else {
                    if(Base) S.Readback->Unlock();
                    S.State.Store(Idle);
                }
            }
            if(!FreeSlot) return;
            auto& S=*FreeSlot;
            auto* Tex=Resource->GetRenderTargetTexture().GetReference();
            if(!Tex || Tex->GetDesc().Extent!=FIntPoint(Size,Size)) return;
            if(!S.Readback || S.Width!=Size) S.Readback=MakeUnique<FRHIGPUTextureReadback>(TEXT("CompanionOverlay"));
            S.Width=Size;
            S.Sequence=++Serial;
            S.Readback->EnqueueCopy(Cmd,Tex);
            S.State.Store(Copying);
        });
    }
    bool Take(int Size,TArray<FColor>& Out) {
        FSlot* Latest=nullptr;
        for(auto& S:Slots) {
            if(S.State.Load()!=Ready) continue;
            if(S.Width==Size && (!Latest || S.Sequence>Latest->Sequence)) {
                if(Latest) Latest->State.Store(Idle);
                Latest=&S;
            } else S.State.Store(Idle);
        }
        if(!Latest) return false;
        Latest->State.Store(Reading);
        Swap(Out,Latest->Pixels);
        Latest->State.Store(Idle);
        return true;
    }
};
