// What the approved mockups show at every screen height from 768 to 1440 rows, with the games' own letters measured.
// Made by a script from the mockups' rules; not edited by hand. A layout: the row height and the whole height, then
// its items: gN a space, line, [a title], name=value ("!" in the warning letters, "/2" the value under the name).
#pragma once

struct TextWidth {
    bool zeus;
    const char *text;
    core::ui::side_rows::Letters letters;
    int width;
};
const TextWidth kWidths[] = {
    {false, "0 (0%)", core::ui::side_rows::Letters::Value, 45},
    {false, "1", core::ui::side_rows::Letters::Value, 4},
    {false, "1", core::ui::side_rows::Letters::Warning, 4},
    {false, "1 discontented", core::ui::side_rows::Letters::Warning, 89},
    {false, "12 (3%)", core::ui::side_rows::Letters::Value, 48},
    {false, "2", core::ui::side_rows::Letters::Value, 6},
    {false, "2 discontented", core::ui::side_rows::Letters::Warning, 91},
    {false, "6 months", core::ui::side_rows::Letters::Value, 60},
    {false, "7", core::ui::side_rows::Letters::Value, 8},
    {false, "Angry", core::ui::side_rows::Letters::Warning, 39},
    {false, "Bodhidharma", core::ui::side_rows::Letters::Name, 84},
    {false, "Confucius", core::ui::side_rows::Letters::Name, 61},
    {false, "Contented", core::ui::side_rows::Letters::Name, 63},
    {false, "Contented", core::ui::side_rows::Letters::Value, 63},
    {false, "Enemies attacking!", core::ui::side_rows::Letters::Warning, 117},
    {false, "Enemy army", core::ui::side_rows::Letters::Name, 77},
    {false, "Guan Di", core::ui::side_rows::Letters::Name, 52},
    {false, "Guan Yin", core::ui::side_rows::Letters::Name, 58},
    {false, "Happy", core::ui::side_rows::Letters::Name, 40},
    {false, "Happy", core::ui::side_rows::Letters::Value, 40},
    {false, "Heroes", core::ui::side_rows::Letters::Name, 45},
    {false, "Heroes", core::ui::side_rows::Letters::Title, 45},
    {false, "Huang Di", core::ui::side_rows::Letters::Name, 60},
    {false, "Joyful", core::ui::side_rows::Letters::Name, 37},
    {false, "Joyful", core::ui::side_rows::Letters::Value, 37},
    {false, "Mencius", core::ui::side_rows::Letters::Name, 53},
    {false, "Neglected", core::ui::side_rows::Letters::Warning, 62},
    {false, "No known threats", core::ui::side_rows::Letters::Name, 115},
    {false, "Nu Wa", core::ui::side_rows::Letters::Name, 46},
    {false, "Pleased", core::ui::side_rows::Letters::Name, 48},
    {false, "Pleased", core::ui::side_rows::Letters::Value, 48},
    {false, "Shen Nong", core::ui::side_rows::Letters::Name, 70},
    {false, "Sun Tzu", core::ui::side_rows::Letters::Name, 53},
    {false, "Sun Wu Kong", core::ui::side_rows::Letters::Name, 90},
    {false, "Unemployed", core::ui::side_rows::Letters::Name, 78},
    {false, "Unhappy", core::ui::side_rows::Letters::Warning, 56},
    {false, "Xi Wang Mu", core::ui::side_rows::Letters::Name, 87},
    {false, "Zao Jun", core::ui::side_rows::Letters::Name, 49},
    {true, "0 (0%)", core::ui::side_rows::Letters::Value, 47},
    {true, "12345", core::ui::side_rows::Letters::Value, 32},
    {true, "17 (0%)", core::ui::side_rows::Letters::Value, 49},
    {true, "24 months", core::ui::side_rows::Letters::Value, 64},
    {true, "562 (8%)", core::ui::side_rows::Letters::Value, 57},
    {true, "Aphrodite", core::ui::side_rows::Letters::Name, 58},
    {true, "Apollo", core::ui::side_rows::Letters::Name, 41},
    {true, "Ares", core::ui::side_rows::Letters::Name, 26},
    {true, "Artemis", core::ui::side_rows::Letters::Name, 45},
    {true, "Athena", core::ui::side_rows::Letters::Name, 46},
    {true, "Away on quest", core::ui::side_rows::Letters::Value, 100},
    {true, "Bellerophon", core::ui::side_rows::Letters::Name, 68},
    {true, "Can come", core::ui::side_rows::Letters::Value, 58},
    {true, "Demeter", core::ui::side_rows::Letters::Name, 50},
    {true, "Dionysus", core::ui::side_rows::Letters::Name, 53},
    {true, "Enemies attacking!", core::ui::side_rows::Letters::Warning, 111},
    {true, "Enemy army", core::ui::side_rows::Letters::Name, 74},
    {true, "Gods", core::ui::side_rows::Letters::Title, 29},
    {true, "Hephaestus", core::ui::side_rows::Letters::Name, 68},
    {true, "Hercules", core::ui::side_rows::Letters::Name, 53},
    {true, "Hermes", core::ui::side_rows::Letters::Name, 40},
    {true, "Heroes", core::ui::side_rows::Letters::Title, 38},
    {true, "In the city", core::ui::side_rows::Letters::Value, 67},
    {true, "Jason", core::ui::side_rows::Letters::Name, 36},
    {true, "No known threats", core::ui::side_rows::Letters::Name, 114},
    {true, "On a quest", core::ui::side_rows::Letters::Value, 71},
    {true, "Poseidon", core::ui::side_rows::Letters::Name, 48},
    {true, "Residing in city", core::ui::side_rows::Letters::Value, 90},
    {true, "Unemployed", core::ui::side_rows::Letters::Name, 74},
    {true, "Workers needed", core::ui::side_rows::Letters::Name, 96},
    {true, "almost ready", core::ui::side_rows::Letters::Value, 84},
    {true, "being built", core::ui::side_rows::Letters::Value, 63},
    {true, "can be called", core::ui::side_rows::Letters::Value, 86},
    {true, "finishing up", core::ui::side_rows::Letters::Value, 65},
    {true, "just blessed", core::ui::side_rows::Letters::Value, 76},
    {true, "needs sacrifice", core::ui::side_rows::Letters::Value, 86},
    {true, "not yet", core::ui::side_rows::Letters::Value, 50},
    {true, "too busy", core::ui::side_rows::Letters::Value, 55},
    {true, "will help", core::ui::side_rows::Letters::Value, 57},
    {true, "with others", core::ui::side_rows::Letters::Value, 74},
};

struct Expected {
    const char *name; // the case
    int from;         // the height from which this is shown
    const char *layout;
};
const Expected kExpected[] = {
    {"emperor, twelve, two upset", 768,
     ""},
    {"emperor, twelve, two upset", 871,
     "p13 h21|g8|Enemy army=6 months"},
    {"emperor, twelve, two upset", 872,
     "p14 h22|g8|Enemy army=6 months"},
    {"emperor, twelve, two upset", 889,
     "p13 h39|g8|Enemy army=6 months|g5|Heroes=2 discontented!"},
    {"emperor, twelve, two upset", 891,
     "p14 h41|g8|Enemy army=6 months|g5|Heroes=2 discontented!"},
    {"emperor, twelve, two upset", 907,
     "p13 h57|g8|Unemployed=12 (3%)|g5|Enemy army=6 months|g5|Heroes=2 discontented!"},
    {"emperor, twelve, two upset", 910,
     "p14 h60|g8|Unemployed=12 (3%)|g5|Enemy army=6 months|g5|Heroes=2 discontented!"},
    {"emperor, twelve, two upset", 964,
     "p13 h114|g8|Enemy army=6 months|g8|[Heroes]|g5|Angry!=1!|Neglected!=1!|Contented=7|Pleased=2|Happy=1"},
    {"emperor, twelve, two upset", 970,
     "p14 h120|g8|Enemy army=6 months|g8|[Heroes]|g5|Angry!=1!|Neglected!=1!|Contented=7|Pleased=2|Happy=1"},
    {"emperor, twelve, two upset", 982,
     "p13 h132|g8|Unemployed=12 (3%)|g5|Enemy army=6 months|g8|[Heroes]|g5|Angry!=1!|Neglected!=1!|"
     "Contented=7|Pleased=2|Happy=1"},
    {"emperor, twelve, two upset", 989,
     "p13 h139|g8|Unemployed=12 (3%)|g5|Enemy army=6 months|line|[Heroes]|g5|Angry!=1!|Neglected!=1!|"
     "Contented=7|Pleased=2|Happy=1"},
    {"emperor, twelve, two upset", 996,
     "p14 h146|g8|Unemployed=12 (3%)|g5|Enemy army=6 months|line|[Heroes]|g5|Angry!=1!|Neglected!=1!|"
     "Contented=7|Pleased=2|Happy=1"},
    {"emperor, twelve, two upset", 1035,
     "p13 h185|g8|Enemy army=6 months|g8|Nu Wa=Happy|Shen Nong=Angry!|Huang Di=Neglected!|"
     "Xi Wang Mu=Contented|Zao Jun=Pleased|Guan Di=Contented|Guan Yin=Contented|Bodhidharma=Contented|"
     "Sun Wu Kong=Pleased|Confucius=Contented|Sun Tzu=Contented|Mencius=Contented"},
    {"emperor, twelve, two upset", 1048,
     "p14 h198|g8|Enemy army=6 months|g8|Nu Wa=Happy|Shen Nong=Angry!|Huang Di=Neglected!|"
     "Xi Wang Mu=Contented|Zao Jun=Pleased|Guan Di=Contented|Guan Yin=Contented|Bodhidharma=Contented|"
     "Sun Wu Kong=Pleased|Confucius=Contented|Sun Tzu=Contented|Mencius=Contented"},
    {"emperor, twelve, two upset", 1053,
     "p13 h203|g8|Unemployed=12 (3%)|g5|Enemy army=6 months|g8|Nu Wa=Happy|Shen Nong=Angry!|"
     "Huang Di=Neglected!|Xi Wang Mu=Contented|Zao Jun=Pleased|Guan Di=Contented|Guan Yin=Contented|"
     "Bodhidharma=Contented|Sun Wu Kong=Pleased|Confucius=Contented|Sun Tzu=Contented|Mencius=Contented"},
    {"emperor, twelve, two upset", 1060,
     "p13 h210|g8|Unemployed=12 (3%)|g5|Enemy army=6 months|line|Nu Wa=Happy|Shen Nong=Angry!|"
     "Huang Di=Neglected!|Xi Wang Mu=Contented|Zao Jun=Pleased|Guan Di=Contented|Guan Yin=Contented|"
     "Bodhidharma=Contented|Sun Wu Kong=Pleased|Confucius=Contented|Sun Tzu=Contented|Mencius=Contented"},
    {"emperor, twelve, two upset", 1074,
     "p14 h224|g8|Unemployed=12 (3%)|g5|Enemy army=6 months|line|Nu Wa=Happy|Shen Nong=Angry!|"
     "Huang Di=Neglected!|Xi Wang Mu=Contented|Zao Jun=Pleased|Guan Di=Contented|Guan Yin=Contented|"
     "Bodhidharma=Contented|Sun Wu Kong=Pleased|Confucius=Contented|Sun Tzu=Contented|Mencius=Contented"},
    {"emperor, twelve, two upset", 1080,
     "p13 h230|g8|Unemployed=12 (3%)|g5|Enemy army=6 months|line|[Heroes]|g5|Nu Wa=Happy|Shen Nong=Angry!|"
     "Huang Di=Neglected!|Xi Wang Mu=Contented|Zao Jun=Pleased|Guan Di=Contented|Guan Yin=Contented|"
     "Bodhidharma=Contented|Sun Wu Kong=Pleased|Confucius=Contented|Sun Tzu=Contented|Mencius=Contented"},
    {"emperor, twelve, two upset", 1094,
     "p14 h244|g8|Unemployed=12 (3%)|g5|Enemy army=6 months|line|[Heroes]|g5|Nu Wa=Happy|Shen Nong=Angry!|"
     "Huang Di=Neglected!|Xi Wang Mu=Contented|Zao Jun=Pleased|Guan Di=Contented|Guan Yin=Contented|"
     "Bodhidharma=Contented|Sun Wu Kong=Pleased|Confucius=Contented|Sun Tzu=Contented|Mencius=Contented"},
    {"emperor, twelve, none upset", 768,
     ""},
    {"emperor, twelve, none upset", 871,
     "p13 h21|g8|Enemy army=6 months"},
    {"emperor, twelve, none upset", 872,
     "p14 h22|g8|Enemy army=6 months"},
    {"emperor, twelve, none upset", 889,
     "p13 h39|g8|Unemployed=12 (3%)|g5|Enemy army=6 months"},
    {"emperor, twelve, none upset", 891,
     "p14 h41|g8|Unemployed=12 (3%)|g5|Enemy army=6 months"},
    {"emperor, twelve, none upset", 951,
     "p13 h101|g8|Enemy army=6 months|g8|[Heroes]|g5|Contented=7|Pleased=2|Happy=1|Joyful=2"},
    {"emperor, twelve, none upset", 956,
     "p14 h106|g8|Enemy army=6 months|g8|[Heroes]|g5|Contented=7|Pleased=2|Happy=1|Joyful=2"},
    {"emperor, twelve, none upset", 969,
     "p13 h119|g8|Unemployed=12 (3%)|g5|Enemy army=6 months|g8|[Heroes]|g5|Contented=7|Pleased=2|Happy=1|"
     "Joyful=2"},
    {"emperor, twelve, none upset", 975,
     "p14 h125|g8|Unemployed=12 (3%)|g5|Enemy army=6 months|g8|[Heroes]|g5|Contented=7|Pleased=2|Happy=1|"
     "Joyful=2"},
    {"emperor, twelve, none upset", 976,
     "p13 h126|g8|Unemployed=12 (3%)|g5|Enemy army=6 months|line|[Heroes]|g5|Contented=7|Pleased=2|"
     "Happy=1|Joyful=2"},
    {"emperor, twelve, none upset", 982,
     "p14 h132|g8|Unemployed=12 (3%)|g5|Enemy army=6 months|line|[Heroes]|g5|Contented=7|Pleased=2|"
     "Happy=1|Joyful=2"},
    {"emperor, twelve, none upset", 1035,
     "p13 h185|g8|Enemy army=6 months|g8|Nu Wa=Happy|Shen Nong=Joyful|Huang Di=Joyful|"
     "Xi Wang Mu=Contented|Zao Jun=Pleased|Guan Di=Contented|Guan Yin=Contented|Bodhidharma=Contented|"
     "Sun Wu Kong=Pleased|Confucius=Contented|Sun Tzu=Contented|Mencius=Contented"},
    {"emperor, twelve, none upset", 1048,
     "p14 h198|g8|Enemy army=6 months|g8|Nu Wa=Happy|Shen Nong=Joyful|Huang Di=Joyful|"
     "Xi Wang Mu=Contented|Zao Jun=Pleased|Guan Di=Contented|Guan Yin=Contented|Bodhidharma=Contented|"
     "Sun Wu Kong=Pleased|Confucius=Contented|Sun Tzu=Contented|Mencius=Contented"},
    {"emperor, twelve, none upset", 1053,
     "p13 h203|g8|Unemployed=12 (3%)|g5|Enemy army=6 months|g8|Nu Wa=Happy|Shen Nong=Joyful|"
     "Huang Di=Joyful|Xi Wang Mu=Contented|Zao Jun=Pleased|Guan Di=Contented|Guan Yin=Contented|"
     "Bodhidharma=Contented|Sun Wu Kong=Pleased|Confucius=Contented|Sun Tzu=Contented|Mencius=Contented"},
    {"emperor, twelve, none upset", 1060,
     "p13 h210|g8|Unemployed=12 (3%)|g5|Enemy army=6 months|line|Nu Wa=Happy|Shen Nong=Joyful|"
     "Huang Di=Joyful|Xi Wang Mu=Contented|Zao Jun=Pleased|Guan Di=Contented|Guan Yin=Contented|"
     "Bodhidharma=Contented|Sun Wu Kong=Pleased|Confucius=Contented|Sun Tzu=Contented|Mencius=Contented"},
    {"emperor, twelve, none upset", 1074,
     "p14 h224|g8|Unemployed=12 (3%)|g5|Enemy army=6 months|line|Nu Wa=Happy|Shen Nong=Joyful|"
     "Huang Di=Joyful|Xi Wang Mu=Contented|Zao Jun=Pleased|Guan Di=Contented|Guan Yin=Contented|"
     "Bodhidharma=Contented|Sun Wu Kong=Pleased|Confucius=Contented|Sun Tzu=Contented|Mencius=Contented"},
    {"emperor, twelve, none upset", 1080,
     "p13 h230|g8|Unemployed=12 (3%)|g5|Enemy army=6 months|line|[Heroes]|g5|Nu Wa=Happy|Shen Nong=Joyful|"
     "Huang Di=Joyful|Xi Wang Mu=Contented|Zao Jun=Pleased|Guan Di=Contented|Guan Yin=Contented|"
     "Bodhidharma=Contented|Sun Wu Kong=Pleased|Confucius=Contented|Sun Tzu=Contented|Mencius=Contented"},
    {"emperor, twelve, none upset", 1094,
     "p14 h244|g8|Unemployed=12 (3%)|g5|Enemy army=6 months|line|[Heroes]|g5|Nu Wa=Happy|Shen Nong=Joyful|"
     "Huang Di=Joyful|Xi Wang Mu=Contented|Zao Jun=Pleased|Guan Di=Contented|Guan Yin=Contented|"
     "Bodhidharma=Contented|Sun Wu Kong=Pleased|Confucius=Contented|Sun Tzu=Contented|Mencius=Contented"},
    {"emperor, two, one upset", 768,
     ""},
    {"emperor, two, one upset", 871,
     "p13 h21|g8|Enemy army=6 months"},
    {"emperor, two, one upset", 872,
     "p14 h22|g8|Enemy army=6 months"},
    {"emperor, two, one upset", 889,
     "p13 h39|g8|Enemy army=6 months|g5|Heroes=1 discontented!"},
    {"emperor, two, one upset", 891,
     "p14 h41|g8|Enemy army=6 months|g5|Heroes=1 discontented!"},
    {"emperor, two, one upset", 905,
     "p13 h55|g8|Enemy army=6 months|g8|Nu Wa=Happy|Shen Nong=Unhappy!"},
    {"emperor, two, one upset", 908,
     "p14 h58|g8|Enemy army=6 months|g8|Nu Wa=Happy|Shen Nong=Unhappy!"},
    {"emperor, two, one upset", 923,
     "p13 h73|g8|Unemployed=12 (3%)|g5|Enemy army=6 months|g8|Nu Wa=Happy|Shen Nong=Unhappy!"},
    {"emperor, two, one upset", 927,
     "p14 h77|g8|Unemployed=12 (3%)|g5|Enemy army=6 months|g8|Nu Wa=Happy|Shen Nong=Unhappy!"},
    {"emperor, two, one upset", 930,
     "p13 h80|g8|Unemployed=12 (3%)|g5|Enemy army=6 months|line|Nu Wa=Happy|Shen Nong=Unhappy!"},
    {"emperor, two, one upset", 934,
     "p14 h84|g8|Unemployed=12 (3%)|g5|Enemy army=6 months|line|Nu Wa=Happy|Shen Nong=Unhappy!"},
    {"emperor, two, one upset", 950,
     "p13 h100|g8|Unemployed=12 (3%)|g5|Enemy army=6 months|line|[Heroes]|g5|Nu Wa=Happy|"
     "Shen Nong=Unhappy!"},
    {"emperor, two, one upset", 954,
     "p14 h104|g8|Unemployed=12 (3%)|g5|Enemy army=6 months|line|[Heroes]|g5|Nu Wa=Happy|"
     "Shen Nong=Unhappy!"},
    {"emperor, under attack", 768,
     ""},
    {"emperor, under attack", 871,
     "p13 h21|g8|Enemies attacking!!="},
    {"emperor, under attack", 872,
     "p14 h22|g8|Enemies attacking!!="},
    {"emperor, under attack", 889,
     "p13 h39|g8|Enemies attacking!!=|g5|Heroes=2 discontented!"},
    {"emperor, under attack", 891,
     "p14 h41|g8|Enemies attacking!!=|g5|Heroes=2 discontented!"},
    {"emperor, under attack", 907,
     "p13 h57|g8|Unemployed=12 (3%)|g5|Enemies attacking!!=|g5|Heroes=2 discontented!"},
    {"emperor, under attack", 910,
     "p14 h60|g8|Unemployed=12 (3%)|g5|Enemies attacking!!=|g5|Heroes=2 discontented!"},
    {"emperor, under attack", 964,
     "p13 h114|g8|Enemies attacking!!=|g8|[Heroes]|g5|Angry!=1!|Neglected!=1!|Contented=7|Pleased=2|"
     "Happy=1"},
    {"emperor, under attack", 970,
     "p14 h120|g8|Enemies attacking!!=|g8|[Heroes]|g5|Angry!=1!|Neglected!=1!|Contented=7|Pleased=2|"
     "Happy=1"},
    {"emperor, under attack", 982,
     "p13 h132|g8|Unemployed=12 (3%)|g5|Enemies attacking!!=|g8|[Heroes]|g5|Angry!=1!|Neglected!=1!|"
     "Contented=7|Pleased=2|Happy=1"},
    {"emperor, under attack", 989,
     "p13 h139|g8|Unemployed=12 (3%)|g5|Enemies attacking!!=|line|[Heroes]|g5|Angry!=1!|Neglected!=1!|"
     "Contented=7|Pleased=2|Happy=1"},
    {"emperor, under attack", 996,
     "p14 h146|g8|Unemployed=12 (3%)|g5|Enemies attacking!!=|line|[Heroes]|g5|Angry!=1!|Neglected!=1!|"
     "Contented=7|Pleased=2|Happy=1"},
    {"emperor, under attack", 1035,
     "p13 h185|g8|Enemies attacking!!=|g8|Nu Wa=Happy|Shen Nong=Angry!|Huang Di=Neglected!|"
     "Xi Wang Mu=Contented|Zao Jun=Pleased|Guan Di=Contented|Guan Yin=Contented|Bodhidharma=Contented|"
     "Sun Wu Kong=Pleased|Confucius=Contented|Sun Tzu=Contented|Mencius=Contented"},
    {"emperor, under attack", 1048,
     "p14 h198|g8|Enemies attacking!!=|g8|Nu Wa=Happy|Shen Nong=Angry!|Huang Di=Neglected!|"
     "Xi Wang Mu=Contented|Zao Jun=Pleased|Guan Di=Contented|Guan Yin=Contented|Bodhidharma=Contented|"
     "Sun Wu Kong=Pleased|Confucius=Contented|Sun Tzu=Contented|Mencius=Contented"},
    {"emperor, under attack", 1053,
     "p13 h203|g8|Unemployed=12 (3%)|g5|Enemies attacking!!=|g8|Nu Wa=Happy|Shen Nong=Angry!|"
     "Huang Di=Neglected!|Xi Wang Mu=Contented|Zao Jun=Pleased|Guan Di=Contented|Guan Yin=Contented|"
     "Bodhidharma=Contented|Sun Wu Kong=Pleased|Confucius=Contented|Sun Tzu=Contented|Mencius=Contented"},
    {"emperor, under attack", 1060,
     "p13 h210|g8|Unemployed=12 (3%)|g5|Enemies attacking!!=|line|Nu Wa=Happy|Shen Nong=Angry!|"
     "Huang Di=Neglected!|Xi Wang Mu=Contented|Zao Jun=Pleased|Guan Di=Contented|Guan Yin=Contented|"
     "Bodhidharma=Contented|Sun Wu Kong=Pleased|Confucius=Contented|Sun Tzu=Contented|Mencius=Contented"},
    {"emperor, under attack", 1074,
     "p14 h224|g8|Unemployed=12 (3%)|g5|Enemies attacking!!=|line|Nu Wa=Happy|Shen Nong=Angry!|"
     "Huang Di=Neglected!|Xi Wang Mu=Contented|Zao Jun=Pleased|Guan Di=Contented|Guan Yin=Contented|"
     "Bodhidharma=Contented|Sun Wu Kong=Pleased|Confucius=Contented|Sun Tzu=Contented|Mencius=Contented"},
    {"emperor, under attack", 1080,
     "p13 h230|g8|Unemployed=12 (3%)|g5|Enemies attacking!!=|line|[Heroes]|g5|Nu Wa=Happy|"
     "Shen Nong=Angry!|Huang Di=Neglected!|Xi Wang Mu=Contented|Zao Jun=Pleased|Guan Di=Contented|"
     "Guan Yin=Contented|Bodhidharma=Contented|Sun Wu Kong=Pleased|Confucius=Contented|Sun Tzu=Contented|"
     "Mencius=Contented"},
    {"emperor, under attack", 1094,
     "p14 h244|g8|Unemployed=12 (3%)|g5|Enemies attacking!!=|line|[Heroes]|g5|Nu Wa=Happy|"
     "Shen Nong=Angry!|Huang Di=Neglected!|Xi Wang Mu=Contented|Zao Jun=Pleased|Guan Di=Contented|"
     "Guan Yin=Contented|Bodhidharma=Contented|Sun Wu Kong=Pleased|Confucius=Contented|Sun Tzu=Contented|"
     "Mencius=Contented"},
    {"emperor, no heroes", 768,
     ""},
    {"emperor, no heroes", 871,
     "p13 h21|g8|No known threats="},
    {"emperor, no heroes", 872,
     "p14 h22|g8|No known threats="},
    {"emperor, no heroes", 889,
     "p13 h39|g8|Unemployed=0 (0%)|g5|No known threats="},
    {"emperor, no heroes", 891,
     "p14 h41|g8|Unemployed=0 (0%)|g5|No known threats="},
    {"zeus, gods and heroes", 768,
     ""},
    {"zeus, gods and heroes", 843,
     "p13 h21|g8|No known threats="},
    {"zeus, gods and heroes", 861,
     "p13 h39|g8|Unemployed=562 (8%)|g5|No known threats="},
    {"zeus, gods and heroes", 903,
     "p13 h81|g8|No known threats=|g8|Apollo=will help|Hermes=finishing up|Athena=will help|"
     "Hephaestus=being built"},
    {"zeus, gods and heroes", 921,
     "p13 h99|g8|Unemployed=562 (8%)|g5|No known threats=|g8|Apollo=will help|Hermes=finishing up|"
     "Athena=will help|Hephaestus=being built"},
    {"zeus, gods and heroes", 928,
     "p13 h106|g8|Unemployed=562 (8%)|g5|No known threats=|line|Apollo=will help|Hermes=finishing up|"
     "Athena=will help|Hephaestus=being built"},
    {"zeus, gods and heroes", 946,
     "p13 h124|g8|Unemployed=562 (8%)|g5|No known threats=|line|[Gods]|g5|Apollo=will help|"
     "Hermes=finishing up|Athena=will help|Hephaestus=being built"},
    {"zeus, gods and heroes", 963,
     "p13 h141|g8|No known threats=|g8|Apollo=will help|Hermes=finishing up|Athena=will help|"
     "Hephaestus=being built|g8|Hercules=Residing in city|Bellerophon=can be called/2|Jason=Away on quest"},
    {"zeus, gods and heroes", 981,
     "p13 h159|g8|Unemployed=562 (8%)|g5|No known threats=|g8|Apollo=will help|Hermes=finishing up|"
     "Athena=will help|Hephaestus=being built|g8|Hercules=Residing in city|Bellerophon=can be called/2|"
     "Jason=Away on quest"},
    {"zeus, gods and heroes", 995,
     "p13 h173|g8|Unemployed=562 (8%)|g5|No known threats=|line|Apollo=will help|Hermes=finishing up|"
     "Athena=will help|Hephaestus=being built|line|Hercules=Residing in city|Bellerophon=can be called/2|"
     "Jason=Away on quest"},
    {"zeus, gods and heroes", 1031,
     "p13 h209|g8|Unemployed=562 (8%)|g5|No known threats=|line|[Gods]|g5|Apollo=will help|"
     "Hermes=finishing up|Athena=will help|Hephaestus=being built|line|[Heroes]|g5|"
     "Hercules=Residing in city|Bellerophon=can be called/2|Jason=Away on quest"},
    {"zeus, gods and heroes, short words", 768,
     ""},
    {"zeus, gods and heroes, short words", 843,
     "p13 h21|g8|No known threats="},
    {"zeus, gods and heroes, short words", 861,
     "p13 h39|g8|Unemployed=562 (8%)|g5|No known threats="},
    {"zeus, gods and heroes, short words", 890,
     "p13 h68|g8|No known threats=|g8|Hercules=In the city|Bellerophon=Can come|Jason=On a quest"},
    {"zeus, gods and heroes, short words", 903,
     "p13 h81|g8|No known threats=|g8|Apollo=will help|Hermes=finishing up|Athena=will help|"
     "Hephaestus=being built"},
    {"zeus, gods and heroes, short words", 921,
     "p13 h99|g8|Unemployed=562 (8%)|g5|No known threats=|g8|Apollo=will help|Hermes=finishing up|"
     "Athena=will help|Hephaestus=being built"},
    {"zeus, gods and heroes, short words", 928,
     "p13 h106|g8|Unemployed=562 (8%)|g5|No known threats=|line|Apollo=will help|Hermes=finishing up|"
     "Athena=will help|Hephaestus=being built"},
    {"zeus, gods and heroes, short words", 946,
     "p13 h124|g8|Unemployed=562 (8%)|g5|No known threats=|line|[Gods]|g5|Apollo=will help|"
     "Hermes=finishing up|Athena=will help|Hephaestus=being built"},
    {"zeus, gods and heroes, short words", 950,
     "p13 h128|g8|No known threats=|g8|Apollo=will help|Hermes=finishing up|Athena=will help|"
     "Hephaestus=being built|g8|Hercules=In the city|Bellerophon=Can come|Jason=On a quest"},
    {"zeus, gods and heroes, short words", 968,
     "p13 h146|g8|Unemployed=562 (8%)|g5|No known threats=|g8|Apollo=will help|Hermes=finishing up|"
     "Athena=will help|Hephaestus=being built|g8|Hercules=In the city|Bellerophon=Can come|"
     "Jason=On a quest"},
    {"zeus, gods and heroes, short words", 982,
     "p13 h160|g8|Unemployed=562 (8%)|g5|No known threats=|line|Apollo=will help|Hermes=finishing up|"
     "Athena=will help|Hephaestus=being built|line|Hercules=In the city|Bellerophon=Can come|"
     "Jason=On a quest"},
    {"zeus, gods and heroes, short words", 1018,
     "p13 h196|g8|Unemployed=562 (8%)|g5|No known threats=|line|[Gods]|g5|Apollo=will help|"
     "Hermes=finishing up|Athena=will help|Hephaestus=being built|line|[Heroes]|g5|Hercules=In the city|"
     "Bellerophon=Can come|Jason=On a quest"},
    {"zeus, four gods", 768,
     ""},
    {"zeus, four gods", 843,
     "p13 h21|g8|No known threats="},
    {"zeus, four gods", 861,
     "p13 h39|g8|Unemployed=17 (0%)|g5|No known threats="},
    {"zeus, four gods", 903,
     "p13 h81|g8|No known threats=|g8|Demeter=will help|Apollo=will help|Artemis=will help|Ares=will help"},
    {"zeus, four gods", 921,
     "p13 h99|g8|Unemployed=17 (0%)|g5|No known threats=|g8|Demeter=will help|Apollo=will help|"
     "Artemis=will help|Ares=will help"},
    {"zeus, four gods", 928,
     "p13 h106|g8|Unemployed=17 (0%)|g5|No known threats=|line|Demeter=will help|Apollo=will help|"
     "Artemis=will help|Ares=will help"},
    {"zeus, four gods", 946,
     "p13 h124|g8|Unemployed=17 (0%)|g5|No known threats=|line|[Gods]|g5|Demeter=will help|"
     "Apollo=will help|Artemis=will help|Ares=will help"},
    {"zeus, heroes only", 768,
     ""},
    {"zeus, heroes only", 843,
     "p13 h21|g8|No known threats="},
    {"zeus, heroes only", 861,
     "p13 h39|g8|Unemployed=562 (8%)|g5|No known threats="},
    {"zeus, heroes only", 903,
     "p13 h81|g8|No known threats=|g8|Hercules=Residing in city|Bellerophon=can be called/2|"
     "Jason=Away on quest"},
    {"zeus, heroes only", 921,
     "p13 h99|g8|Unemployed=562 (8%)|g5|No known threats=|g8|Hercules=Residing in city|"
     "Bellerophon=can be called/2|Jason=Away on quest"},
    {"zeus, heroes only", 928,
     "p13 h106|g8|Unemployed=562 (8%)|g5|No known threats=|line|Hercules=Residing in city|"
     "Bellerophon=can be called/2|Jason=Away on quest"},
    {"zeus, heroes only", 946,
     "p13 h124|g8|Unemployed=562 (8%)|g5|No known threats=|line|[Heroes]|g5|Hercules=Residing in city|"
     "Bellerophon=can be called/2|Jason=Away on quest"},
    {"zeus, under attack", 768,
     ""},
    {"zeus, under attack", 843,
     "p13 h21|g8|Enemies attacking!!="},
    {"zeus, under attack", 861,
     "p13 h39|g8|Unemployed=562 (8%)|g5|Enemies attacking!!="},
    {"zeus, under attack", 903,
     "p13 h81|g8|Enemies attacking!!=|g8|Apollo=will help|Hermes=finishing up|Athena=will help|"
     "Hephaestus=being built"},
    {"zeus, under attack", 921,
     "p13 h99|g8|Unemployed=562 (8%)|g5|Enemies attacking!!=|g8|Apollo=will help|Hermes=finishing up|"
     "Athena=will help|Hephaestus=being built"},
    {"zeus, under attack", 928,
     "p13 h106|g8|Unemployed=562 (8%)|g5|Enemies attacking!!=|line|Apollo=will help|Hermes=finishing up|"
     "Athena=will help|Hephaestus=being built"},
    {"zeus, under attack", 946,
     "p13 h124|g8|Unemployed=562 (8%)|g5|Enemies attacking!!=|line|[Gods]|g5|Apollo=will help|"
     "Hermes=finishing up|Athena=will help|Hephaestus=being built"},
    {"zeus, under attack", 963,
     "p13 h141|g8|Enemies attacking!!=|g8|Apollo=will help|Hermes=finishing up|Athena=will help|"
     "Hephaestus=being built|g8|Hercules=Residing in city|Bellerophon=can be called/2|Jason=Away on quest"},
    {"zeus, under attack", 981,
     "p13 h159|g8|Unemployed=562 (8%)|g5|Enemies attacking!!=|g8|Apollo=will help|Hermes=finishing up|"
     "Athena=will help|Hephaestus=being built|g8|Hercules=Residing in city|Bellerophon=can be called/2|"
     "Jason=Away on quest"},
    {"zeus, under attack", 995,
     "p13 h173|g8|Unemployed=562 (8%)|g5|Enemies attacking!!=|line|Apollo=will help|Hermes=finishing up|"
     "Athena=will help|Hephaestus=being built|line|Hercules=Residing in city|Bellerophon=can be called/2|"
     "Jason=Away on quest"},
    {"zeus, under attack", 1031,
     "p13 h209|g8|Unemployed=562 (8%)|g5|Enemies attacking!!=|line|[Gods]|g5|Apollo=will help|"
     "Hermes=finishing up|Athena=will help|Hephaestus=being built|line|[Heroes]|g5|"
     "Hercules=Residing in city|Bellerophon=can be called/2|Jason=Away on quest"},
    {"zeus, the longest", 768,
     ""},
    {"zeus, the longest", 843,
     "p13 h21|g8|Enemy army=24 months"},
    {"zeus, the longest", 861,
     "p13 h39|g8|Workers needed=12345|g5|Enemy army=24 months"},
    {"zeus, the longest", 903,
     "p13 h81|g8|Enemy army=24 months|g8|Hercules=Residing in city|Bellerophon=can be called/2|"
     "Jason=Away on quest"},
    {"zeus, the longest", 921,
     "p13 h99|g8|Workers needed=12345|g5|Enemy army=24 months|g8|Hercules=Residing in city|"
     "Bellerophon=can be called/2|Jason=Away on quest"},
    {"zeus, the longest", 928,
     "p13 h106|g8|Workers needed=12345|g5|Enemy army=24 months|line|Hercules=Residing in city|"
     "Bellerophon=can be called/2|Jason=Away on quest"},
    {"zeus, the longest", 942,
     "p13 h120|g8|Enemy army=24 months|g8|Hephaestus=needs sacrifice/2|Aphrodite=just blessed|"
     "Poseidon=with others|Dionysus=not yet|Artemis=too busy|Athena=almost ready"},
    {"zeus, the longest", 960,
     "p13 h138|g8|Workers needed=12345|g5|Enemy army=24 months|g8|Hephaestus=needs sacrifice/2|"
     "Aphrodite=just blessed|Poseidon=with others|Dionysus=not yet|Artemis=too busy|Athena=almost ready"},
    {"zeus, the longest", 967,
     "p13 h145|g8|Workers needed=12345|g5|Enemy army=24 months|line|Hephaestus=needs sacrifice/2|"
     "Aphrodite=just blessed|Poseidon=with others|Dionysus=not yet|Artemis=too busy|Athena=almost ready"},
    {"zeus, the longest", 985,
     "p13 h163|g8|Workers needed=12345|g5|Enemy army=24 months|line|[Gods]|g5|"
     "Hephaestus=needs sacrifice/2|Aphrodite=just blessed|Poseidon=with others|Dionysus=not yet|"
     "Artemis=too busy|Athena=almost ready"},
    {"zeus, the longest", 1002,
     "p13 h180|g8|Enemy army=24 months|g8|Hephaestus=needs sacrifice/2|Aphrodite=just blessed|"
     "Poseidon=with others|Dionysus=not yet|Artemis=too busy|Athena=almost ready|g8|"
     "Hercules=Residing in city|Bellerophon=can be called/2|Jason=Away on quest"},
    {"zeus, the longest", 1020,
     "p13 h198|g8|Workers needed=12345|g5|Enemy army=24 months|g8|Hephaestus=needs sacrifice/2|"
     "Aphrodite=just blessed|Poseidon=with others|Dionysus=not yet|Artemis=too busy|Athena=almost ready|"
     "g8|Hercules=Residing in city|Bellerophon=can be called/2|Jason=Away on quest"},
    {"zeus, the longest", 1034,
     "p13 h212|g8|Workers needed=12345|g5|Enemy army=24 months|line|Hephaestus=needs sacrifice/2|"
     "Aphrodite=just blessed|Poseidon=with others|Dionysus=not yet|Artemis=too busy|Athena=almost ready|"
     "line|Hercules=Residing in city|Bellerophon=can be called/2|Jason=Away on quest"},
    {"zeus, the longest", 1070,
     "p13 h248|g8|Workers needed=12345|g5|Enemy army=24 months|line|[Gods]|g5|"
     "Hephaestus=needs sacrifice/2|Aphrodite=just blessed|Poseidon=with others|Dionysus=not yet|"
     "Artemis=too busy|Athena=almost ready|line|[Heroes]|g5|Hercules=Residing in city|"
     "Bellerophon=can be called/2|Jason=Away on quest"},
    {"zeus, the longest, the original side panel", 768,
     ""},
    {"zeus, the longest, the original side panel", 843,
     "p13 h21|g8|Enemy army=24 months"},
    {"zeus, the longest, the original side panel", 861,
     "p13 h39|g8|Workers needed=12345|g5|Enemy army=24 months"},
    {"zeus, the longest, the original side panel", 903,
     "p13 h81|g8|Enemy army=24 months|g8|Hercules=Residing in city|Bellerophon=can be called/2|"
     "Jason=Away on quest"},
    {"zeus, the longest, the original side panel", 921,
     "p13 h99|g8|Workers needed=12345|g5|Enemy army=24 months|g8|Hercules=Residing in city|"
     "Bellerophon=can be called/2|Jason=Away on quest"},
    {"zeus, the longest, the original side panel", 928,
     "p13 h106|g8|Workers needed=12345|g5|Enemy army=24 months|line|Hercules=Residing in city|"
     "Bellerophon=can be called/2|Jason=Away on quest"},
    {"zeus, the longest, the original side panel", 942,
     "p13 h120|g8|Enemy army=24 months|g8|Hephaestus=needs sacrifice/2|Aphrodite=just blessed|"
     "Poseidon=with others|Dionysus=not yet|Artemis=too busy|Athena=almost ready"},
    {"zeus, the longest, the original side panel", 960,
     "p13 h138|g8|Workers needed=12345|g5|Enemy army=24 months|g8|Hephaestus=needs sacrifice/2|"
     "Aphrodite=just blessed|Poseidon=with others|Dionysus=not yet|Artemis=too busy|Athena=almost ready"},
    {"zeus, the longest, the original side panel", 967,
     "p13 h145|g8|Workers needed=12345|g5|Enemy army=24 months|line|Hephaestus=needs sacrifice/2|"
     "Aphrodite=just blessed|Poseidon=with others|Dionysus=not yet|Artemis=too busy|Athena=almost ready"},
    {"zeus, the longest, the original side panel", 985,
     "p13 h163|g8|Workers needed=12345|g5|Enemy army=24 months|line|[Gods]|g5|"
     "Hephaestus=needs sacrifice/2|Aphrodite=just blessed|Poseidon=with others|Dionysus=not yet|"
     "Artemis=too busy|Athena=almost ready"},
    {"zeus, the longest, the original side panel", 1002,
     "p13 h180|g8|Enemy army=24 months|g8|Hephaestus=needs sacrifice/2|Aphrodite=just blessed|"
     "Poseidon=with others|Dionysus=not yet|Artemis=too busy|Athena=almost ready|g8|"
     "Hercules=Residing in city|Bellerophon=can be called/2|Jason=Away on quest"},
    {"zeus, the longest, the original side panel", 1020,
     "p13 h198|g8|Workers needed=12345|g5|Enemy army=24 months|g8|Hephaestus=needs sacrifice/2|"
     "Aphrodite=just blessed|Poseidon=with others|Dionysus=not yet|Artemis=too busy|Athena=almost ready|"
     "g8|Hercules=Residing in city|Bellerophon=can be called/2|Jason=Away on quest"},
    {"zeus, the longest, the original side panel", 1034,
     "p13 h212|g8|Workers needed=12345|g5|Enemy army=24 months|line|Hephaestus=needs sacrifice/2|"
     "Aphrodite=just blessed|Poseidon=with others|Dionysus=not yet|Artemis=too busy|Athena=almost ready|"
     "line|Hercules=Residing in city|Bellerophon=can be called/2|Jason=Away on quest"},
    {"zeus, the longest, the original side panel", 1070,
     "p13 h248|g8|Workers needed=12345|g5|Enemy army=24 months|line|[Gods]|g5|"
     "Hephaestus=needs sacrifice/2|Aphrodite=just blessed|Poseidon=with others|Dionysus=not yet|"
     "Artemis=too busy|Athena=almost ready|line|[Heroes]|g5|Hercules=Residing in city|"
     "Bellerophon=can be called/2|Jason=Away on quest"},
    {"zeus, nothing", 768,
     ""},
    {"zeus, nothing", 843,
     "p13 h21|g8|No known threats="},
    {"zeus, nothing", 861,
     "p13 h39|g8|Unemployed=0 (0%)|g5|No known threats="},
};
