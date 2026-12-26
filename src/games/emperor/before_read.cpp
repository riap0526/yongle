// See before_read.h.
#include "games/emperor/before_read.h"

#include "games/emperor/site.h"

namespace emperor {
namespace {

const Var<unsigned char> kScreen{0x10de045};
const Var<char> kSidebarDialog{0x115f5a0};
const Var<char> kRedraw{0x10de036};
const Var<int> kEditor{0x88ec38}, kTutorialNumber{0x875aa4}, kTutorialGroup{0x1e52218}; // the last: 0x1e511b8 + 0x1060

} // namespace

BeforeRead::BeforeRead()
    : screen(*kScreen), sidebarDialog(*kSidebarDialog), editor(*kEditor), number(*kTutorialNumber),
      group(*kTutorialGroup)
{
}

void BeforeRead::PutBack() const
{
    *kScreen = screen;
    *kSidebarDialog = sidebarDialog;
    *kEditor = editor;
    *kTutorialNumber = number;
    *kTutorialGroup = group;
    *kRedraw = 1;
}

} // namespace emperor
