#include "CD3D11Buffer.h"
#include <d3d9.h>           // D3DUSAGE_DYNAMIC, D3DLOCK_DISCARD
#include <stdlib.h>

CD3D11Buffer::CD3D11Buffer()
    : m_context(NULL), m_buffer(NULL), m_bytes(NULL), m_length(0), m_lockedOffset(0), m_lockedSize(0),
      m_format(D3DFMT_UNKNOWN), m_discarded(false)
{
}

CD3D11Buffer::~CD3D11Buffer()
{
    if (m_buffer) m_buffer->Release();
    if (m_context) m_context->Release();
    free(m_bytes);
}

CD3D11Buffer* CD3D11Buffer::Create(ID3D11Device* device, UINT length, DWORD usage, UINT bind,
                                   D3DFORMAT format)
{
    if (!device || !length)
        return NULL;
    CD3D11Buffer* result = new CD3D11Buffer;
    result->m_length = length;
    result->m_format = format;

    const bool dynamic = (usage & D3DUSAGE_DYNAMIC) != 0;
    D3D11_BUFFER_DESC desc = {};
    desc.ByteWidth = length;
    desc.Usage = dynamic ? D3D11_USAGE_DYNAMIC : D3D11_USAGE_DEFAULT;
    desc.BindFlags = bind;
    desc.CPUAccessFlags = dynamic ? D3D11_CPU_ACCESS_WRITE : 0;
    if (!dynamic)
        result->m_bytes = static_cast<BYTE*>(calloc(length, 1));
    if ((!dynamic && !result->m_bytes) || FAILED(device->CreateBuffer(&desc, NULL, &result->m_buffer)))
    {
        delete result;
        return NULL;
    }
    device->GetImmediateContext(&result->m_context);
    return result;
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

HRESULT CD3D11Buffer::Lock(UINT offset, UINT size, void** data, DWORD flags)
{
    if (!data || m_lockedSize)
        return E_UNEXPECTED;
    if (offset >= m_length || size > m_length - offset)
        return E_INVALIDARG;
    if (!size)
        size = m_length - offset;

    if (m_bytes)
        *data = m_bytes + offset;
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
        const D3D11_BOX box = { m_lockedOffset, 0, 0, m_lockedOffset + m_lockedSize, 1, 1 };
        m_context->UpdateSubresource(m_buffer, 0, &box, m_bytes + m_lockedOffset, 0, 0);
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
