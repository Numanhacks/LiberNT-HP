/*
 * PROJECT:     LiberNT Task Manager
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Choose which D3DKMT adapters the Performance page lists as GPUs
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

static inline BOOL TmGpuAdapterIsSoftwareRenderer(const D3DKMT_ADAPTERTYPE *Type)
{
    return Type->SoftwareDevice && Type->RenderSupported && !Type->DisplaySupported;
}

static inline BOOL TmGpuAdapterListed(const D3DKMT_ADAPTERTYPE *Type, BOOL HardwareRendererPresent)
{
    return !HardwareRendererPresent || !TmGpuAdapterIsSoftwareRenderer(Type);
}
