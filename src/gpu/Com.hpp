// SPDX-License-Identifier: GPL-3.0-or-later
// A COM object released and forgotten, for the Direct3D 9 side.

#pragma once

namespace scene
{
    /// Releases `object` if there is one and sets it to null.
    template <class T>
    void Release(T*& object)
    {
        if (object)
        {
            object->Release();
            object = nullptr;
        }
    }
}
