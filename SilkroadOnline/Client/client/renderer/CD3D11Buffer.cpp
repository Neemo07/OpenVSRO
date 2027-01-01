#include "CD3D11Buffer.h"
#include <d3d9.h>           // D3DUSAGE_DYNAMIC, D3DLOCK_DISCARD
#include <stdlib.h>
#include <string.h>         // memset, memcpy

namespace
{
// Regions are loaded and discarded repeatedly. Recycling small static system-memory copies avoids
// allocating and faulting the same amount of memory for every new set of geometry; the zero-fill
// and whole-buffer rules above still decide what a new buffer exposes.
const UINT kPoolBlock = 256;
const UINT kPoolMaxLength = 64 * 1024;
const UINT kPoolClassCount = kPoolMaxLength / kPoolBlock;
const UINT kPoolMaxBytes = 32 * 1024 * 1024;

BYTE* s_poolHead[kPoolClassCount];
UINT s_poolBytes;
LONG s_poolLock;

void LockPool()
{
    while (InterlockedCompareExchange(&s_poolLock, 1, 0) != 0)
        Sleep(0);
}

void UnlockPool()
{
    InterlockedExchange(&s_poolLock, 0);
}

BYTE* AllocStaticBytes(UINT length)
{
    if (length > kPoolMaxLength)
        return static_cast<BYTE*>(malloc(length));
    const UINT cls = (length - 1) / kPoolBlock;
    const UINT capacity = (cls + 1) * kPoolBlock;
    LockPool();
    BYTE* bytes = s_poolHead[cls];
    if (bytes)
    {
        BYTE* next;
        memcpy(&next, bytes, sizeof(next));
        s_poolHead[cls] = next;
        s_poolBytes -= capacity;
    }
    UnlockPool();
    if (bytes)
        return bytes;
    return static_cast<BYTE*>(malloc(capacity));
}

void FreeStaticBytes(BYTE* bytes, UINT length)
{
    if (length > kPoolMaxLength)
    {
        free(bytes);
        return;
    }
    const UINT cls = (length - 1) / kPoolBlock;
    const UINT capacity = (cls + 1) * kPoolBlock;
    LockPool();
    const bool cached = s_poolBytes + capacity <= kPoolMaxBytes;
    if (cached)
    {
        BYTE* head = s_poolHead[cls];
        memcpy(bytes, &head, sizeof(head));
        s_poolHead[cls] = bytes;
        s_poolBytes += capacity;
    }
    UnlockPool();
    if (!cached)
        free(bytes);
}
}

CD3D11Buffer::CD3D11Buffer()
    : m_context(NULL), m_buffer(NULL), m_bytes(NULL), m_length(0), m_bindFlags(0), m_lockedOffset(0),
      m_lockedSize(0), m_format(D3DFMT_UNKNOWN), m_discarded(false), m_zeroFilled(false), m_fullLock(false)
{
}

CD3D11Buffer::~CD3D11Buffer()
{
    if (m_buffer) m_buffer->Release();
    if (m_context) m_context->Release();
    if (m_bytes)
        FreeStaticBytes(m_bytes, m_length);
}

CD3D11Buffer* CD3D11Buffer::Create(ID3D11Device* device, UINT length, DWORD usage, UINT bind,
                                   D3DFORMAT format)
{
    if (!device || !length)
        return NULL;
    CD3D11Buffer* result = new CD3D11Buffer;
    result->m_length = length;
    result->m_format = format;
    result->m_bindFlags = bind;

    const bool dynamic = (usage & D3DUSAGE_DYNAMIC) != 0;
    if (dynamic)
    {
        D3D11_BUFFER_DESC desc = {};
        desc.ByteWidth = length;
        desc.Usage = D3D11_USAGE_DYNAMIC;
        desc.BindFlags = bind;
        desc.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
        if (FAILED(device->CreateBuffer(&desc, NULL, &result->m_buffer)))
        {
            delete result;
            return NULL;
        }
    }
    else
    {
        result->m_bytes = AllocStaticBytes(length);
        if (!result->m_bytes)
        {
            delete result;
            return NULL;
        }
    }
    device->GetImmediateContext(&result->m_context);
    return result;
}

// The static buffer is created here, the first time it is bound, with the system-memory copy as its
// initial contents. Until then nothing can observe it: the resource handle never left this class.
ID3D11Buffer* CD3D11Buffer::Realize() const
{
    if (!m_buffer && m_bytes && m_context)
    {
        // A whole-buffer lock is a caller overwrite; otherwise preserve the zeroed initial contents.
        if (!m_zeroFilled && !m_fullLock)
        {
            memset(m_bytes, 0, m_length);
            m_zeroFilled = true;
        }
        D3D11_BUFFER_DESC desc = {};
        desc.ByteWidth = m_length;
        desc.Usage = D3D11_USAGE_DEFAULT;
        desc.BindFlags = m_bindFlags;
        const D3D11_SUBRESOURCE_DATA data = { m_bytes, 0, 0 };
        ID3D11Device* device = NULL;
        m_context->GetDevice(&device);
        if (device)
        {
            if (FAILED(device->CreateBuffer(&desc, &data, &m_buffer)))
                m_buffer = NULL;
            device->Release();
        }
    }
    return m_buffer;
}

CD3D11Buffer* CD3D11Buffer::CreateVertexBuffer(ID3D11Device* device, UINT length, DWORD usage)
{
    return Create(device, length, usage, D3D11_BIND_VERTEX_BUFFER, D3DFMT_UNKNOWN);
}

CD3D11Buffer* CD3D11Buffer::CreateIndexBuffer(ID3D11Device* device, UINT length, DWORD usage,
                                              D3DFORMAT format)
{
    if (format != D3DFMT_INDEX16 && format != D3DFMT_INDEX32)
        return NULL;
    return Create(device, length, usage, D3D11_BIND_INDEX_BUFFER, format);
}

void CD3D11Buffer::Release()
{
    delete this;
}

ID3D11Buffer* CD3D11Buffer::Resource() const
{
    return Realize();
}

HRESULT CD3D11Buffer::Lock(UINT offset, UINT size, void** data, DWORD flags)
{
    if (!data || m_lockedSize)
        return E_UNEXPECTED;
    if (offset >= m_length || size > m_length - offset)
        return E_INVALIDARG;
    if (!size)
        size = m_length - offset;

    if (m_bytes)
    {
        if (!m_zeroFilled && !m_fullLock)
        {
            if (offset == 0 && size == m_length)
                m_fullLock = true;
            else
            {
                // A partial first write keeps the zeroed initial contents for the rest.
                memset(m_bytes, 0, m_length);
                m_zeroFilled = true;
            }
        }
        *data = m_bytes + offset;
    }
    else
    {
        const D3D11_MAP map = (flags & D3DLOCK_DISCARD) || !m_discarded ? D3D11_MAP_WRITE_DISCARD
                                                                        : D3D11_MAP_WRITE_NO_OVERWRITE;
        D3D11_MAPPED_SUBRESOURCE mapped;
        HRESULT hr = m_context->Map(m_buffer, 0, map, 0, &mapped);
        if (FAILED(hr))
            return hr;
        m_discarded = true;
        *data = static_cast<BYTE*>(mapped.pData) + offset;
    }
    m_lockedOffset = offset;
    m_lockedSize = size;
    return S_OK;
}

HRESULT CD3D11Buffer::Unlock()
{
    if (!m_lockedSize)
        return E_UNEXPECTED;
    if (m_bytes)
    {
        // Not realized yet: the first bind creates the buffer from the current copy.
        if (m_buffer)
        {
            const D3D11_BOX box = { m_lockedOffset, 0, 0, m_lockedOffset + m_lockedSize, 1, 1 };
            m_context->UpdateSubresource(m_buffer, 0, &box, m_bytes + m_lockedOffset, 0, 0);
        }
    }
    else
        m_context->Unmap(m_buffer, 0);
    m_lockedSize = 0;
    return S_OK;
}

HRESULT CD3D11Buffer::GetDesc(D3DINDEXBUFFER_DESC* desc) const
{
    if (!desc)
        return E_INVALIDARG;
    memset(desc, 0, sizeof(*desc));
    desc->Format = m_format;
    desc->Type = D3DRTYPE_INDEXBUFFER;
    desc->Size = m_length;
    return S_OK;
}
