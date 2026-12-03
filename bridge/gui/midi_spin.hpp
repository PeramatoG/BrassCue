// BrassCue - GPL-3.0.
#pragma once
#include <wx/spinctrl.h>

inline bool ReadUnsignedSpin(const wxSpinCtrl &spin, unsigned &value) {
    const auto text = spin.GetTextValue();
    unsigned long parsed = 0;
    if (text.empty() || text.find_first_not_of("0123456789") != wxString::npos ||
        !text.ToULong(&parsed) || parsed < static_cast<unsigned>(spin.GetMin()) ||
        parsed > static_cast<unsigned>(spin.GetMax()))
        return false;
    value = static_cast<unsigned>(parsed);
    return true;
}
