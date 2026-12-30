#include "CDxSoundXAudio2.h"
#include "BSLib/BSDebug.h"
#include <objbase.h>

// Phase D (not in the original): see CDxSoundXAudio2.h. The 3D listener pose is kept (same
// SDxListenerPose) but XAudio2 has no listener object: positional mixing stays with the
// DirectSound buffers' owner (CPrimSound), so this engine owns device lifetime and the master
// voice only. Distance factor is stored for parity with CDxSound::Create's contract.

CDxSoundXAudio2::CDxSoundXAudio2()
    : m_fDistanceMin(0.0f), m_fDistanceMax(0.0f),
      m_pXAudio2(NULL), m_pMasterVoice(NULL), m_coInitialized(false)
{
    // m_pose seeds its basis in its own constructor (as CDxSound's does).
}

CDxSoundXAudio2::~CDxSoundXAudio2()
{
    Release();
    if (m_coInitialized)
        CoUninitialize();
}

BOOL CDxSoundXAudio2::Create(HWND /*hWnd*/, DWORD /*dwCoopLevel*/, int nRateCode,
                             WORD wBitsPerSample, WORD wChannels, float fDistanceFactor)
{
    Release();
    HRESULT hr = CoInitialize(NULL);
    m_coInitialized = SUCCEEDED(hr);

    if (FAILED(XAudio2Create(&m_pXAudio2, 0, XAUDIO2_DEFAULT_PROCESSOR)))
    {
        BSDebugOutput("XAudio2: XAudio2Create failed\n");
        return FALSE;
    }
    DWORD dwRate = (nRateCode == 8)  ? 8000
                 : (nRateCode == 11) ? 11025
                 : (nRateCode == 44) ? 44100
                 :                     22050;
    WAVEFORMATEX wfMaster = {};
    wfMaster.wFormatTag = WAVE_FORMAT_PCM;
    wfMaster.nChannels = wChannels ? wChannels : 2;
    wfMaster.nSamplesPerSec = dwRate;
    wfMaster.wBitsPerSample = wBitsPerSample ? wBitsPerSample : 16;
    wfMaster.nBlockAlign = wfMaster.nChannels * (wfMaster.wBitsPerSample >> 3);
    wfMaster.nAvgBytesPerSec = wfMaster.nSamplesPerSec * wfMaster.nBlockAlign;
    if (FAILED(m_pXAudio2->CreateMasteringVoice(&m_pMasterVoice, wfMaster.nChannels,
                                                 dwRate, 0, NULL, NULL,
                                                 AudioCategory_GameEffects)) ||
        !m_pMasterVoice)
    {
        BSDebugOutput("XAudio2: CreateMasteringVoice failed\n");
        Release();
        return FALSE;
    }
    (void)fDistanceFactor;   // parity: CDxSound applies it to its 3D listener; XAudio2 has none here
    return TRUE;
}

void CDxSoundXAudio2::Release()
{
    if (m_pMasterVoice)
    {
        m_pMasterVoice->DestroyVoice();
        m_pMasterVoice = NULL;
    }
    if (m_pXAudio2)
    {
        m_pXAudio2->Release();
        m_pXAudio2 = NULL;
    }
}

void CDxSoundXAudio2::SetDistanceRange(float fMin, float fMax)
{
    m_fDistanceMin = fMin;
    m_fDistanceMax = fMax;
}

void CDxSoundXAudio2::SetListenerTransform(const D3DXVECTOR3* pPos, D3DXVECTOR3* pFront,
                                           D3DXVECTOR3* pUp)
{
    m_pose.vPos = *pPos;
    m_pose.vFront = *pFront;
    m_pose.vUp = *pUp;

    // right = front x up (same derivation as CDxSound).
    m_pose.vRight.x = pFront->y * pUp->z - pFront->z * pUp->y;
    m_pose.vRight.y = pFront->z * pUp->x - pFront->x * pUp->z;
    m_pose.vRight.z = pFront->x * pUp->y - pFront->y * pUp->x;
    D3DXVec3Normalize(&m_pose.vRight, &m_pose.vRight);
}

IDirectSound8* CDxSoundXAudio2::GetDirectSound()
{
    return NULL;   // no DirectSound device behind XAudio2; CGame falls back to CDxSound there
}
