// For the offline tests with accents (draw_accents.h): every text of the settings that are registered, as the options
// window asks for them, so that each kind of key is made at least once.
#pragma once

#include "draw_accents.h"

#include "core/options/option_text.h"
#include "core/settings/settings.h"

namespace accents {

// How many settings had their texts asked for.
inline int AskSettingTexts()
{
    namespace cs = core::settings;
    namespace ot = core::options::option_text;
    const int count = cs::Count();
    for (int i = 0; i < count; ++i) {
        SeeShown("setting's name", cs::Label(i));
        SeeShown("setting's help", cs::Help(i));
        SeeShown("setting's unit", cs::Unit(i));
        const ot::Text *t = ot::Find(cs::Get(i).section, cs::Get(i).key);
        if (!t) {
            continue;
        }
        SeeShown("setting's label", ot::Label(*t));
        SeeShown("setting's summary", ot::Summary(*t));
        for (int k = 0; k < t->choiceCount; ++k) {
            SeeShown("choice's help", ot::ChoiceHelp(*t, t->choices[k]));
            SeeShown("choice", ot::ChoiceShown(*t, t->choices[k]));
        }
    }
    return count;
}

} // namespace accents
