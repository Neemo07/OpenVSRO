#pragma once

#include <windows.h>
#include <stddef.h>
#include <mmsystem.h>
#include <dsound.h>
#include <d3dx9math.h>
#include <xaudio2.h>
#include "IDxSound.h"
#include "SDxListenerPose.h"

// CDxSoundXAudio2 (Phase D, not in the original): the IDxSound engine over XAudio2. Same six
// slots as CDxSound; GetDirectSound() returns NULL (there is no DirectSound device), so callers
// that need a device (the streaming music player) must fall back to CDxSound -- CGame picks the
// engine at init: CLIENT_AUDIO=xaudio2 tries this engine first and CDxSound when it fails to
// create or when a DirectSound device is requested.
class CDxSoundXAudio2 : public IDxSound
{
public:
    CDxSoundXAudio2();
    virtual ~CDxSoundXAudio2();

    virtual BOOL Create(HWND hWnd, DWORD dwCoopLevel, int nRateCode,
                        WORD wBitsPerSample, WORD wChannels, float fDistanceFactor) override;
    virtual void Release() override;
    virtual void SetDistanceRange(float fMin, float fMax) override;
    virtual void SetListenerTransform(const D3DXVECTOR3* pPos, D3DXVECTOR3* pFront,
                                      D3DXVECTOR3* pUp) override;
    virtual IDirectSound8* GetDirectSound() override;

    IXAudio2* GetXAudio2() const { return m_pXAudio2; }
    IXAudio2MasteringVoice* GetMasterVoice() const { return m_pMasterVoice; }
    bool IsCreated() const { return m_pXAudio2 != NULL; }

    float m_fDistanceMin;
    float m_fDistanceMax;

private:
    IXAudio2* m_pXAudio2;
    IXAudio2MasteringVoice* m_pMasterVoice;
    SDxListenerPose m_pose;
    bool m_coInitialized;
};
