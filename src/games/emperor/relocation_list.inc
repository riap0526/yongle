// Generated: Yongle's larger tables (src/games/emperor/relocation.cpp, core/hook/relocate.h). Do not edit:
// a new list is made from the exe again. Emperor.exe 1.0.1.0, SHA-256
// 6373328bfc5c4886d9abc9544eb706e89e7d465b18176ea8205fe27aaee53c0e.
// Moved: the two route tables, with every field of the code that names them (by instruction, not by value:
// a variable right after the tables has the same address as their end and stays). The building and figure
// lists are heap lists that only get longer: for them only numbers of the code change.

constexpr DWORD kCodeLow = 0x401000, kCodeHigh = 0x7a8c26;
constexpr std::uint64_t kValuesHash = 0x3261dbba42d0c3eeULL;
constexpr DWORD kSlack = 0x10; // the farthest a field's value lies outside its table, rounded up

const core::relocate::Table kTables[] = {
    {"route_paths", 0x10345c0, 0x10ae6e0, 500}, // 1000 x 500 bytes
    {"route_figures", 0x10ae6e0, 0x10aeeb0, 2}, // 1000 x 2 bytes
};

const core::site::MovedField kFields[] = {
    {0x4e25d7, 1}, // movsx eax, word ptr [edx*2 + 0x10ae6e0]
    {0x4e260b, 1}, // mov word ptr [edx*2 + 0x10ae6e0], bp
    {0x4e263b, 1}, // movsx esi, word ptr [edx*2 + 0x10ae6e0]
    {0x4e2693, 1}, // mov word ptr [eax*2 + 0x10ae6e0], bp
    {0x4e26b2, 1}, // mov word ptr [edx*2 + 0x10ae6e0], bp
    {0x4e79b2, 0}, // mov cl, byte ptr [eax + edi*4 + 0x10345c0]
    {0x4e7bdb, 0}, // mov cl, byte ptr [eax + edi*4 + 0x10345c0]
    {0x4e836a, 1}, // mov word ptr [eax*2 + 0x10ae6e0], bx
    {0x4e89b6, 1}, // mov word ptr [ecx*2 + 0x10ae6e0], dx
    {0x4e8a5e, 1}, // movsx eax, word ptr [edx*2 + 0x10ae6e0]
    {0x4e8a7b, 1}, // mov word ptr [edx*2 + 0x10ae6e0], 0
    {0x4e8aa9, 0}, // mov edi, 0x10345c0
    {0x4e8ab5, 1}, // mov edi, 0x10ae6e0
    {0x4e8ac9, 1}, // mov edi, 0x10ae6e2
    {0x4e8b14, 1}, // cmp edi, 0x10aeeb0
    {0x4e8b23, 1}, // mov ecx, 0x10ae6e2
    {0x4e8b33, 1}, // cmp ecx, 0x10aeeb0
    {0x4e8bb4, 0}, // mov cl, byte ptr [eax + edx*4 + 0x10345c0]
    {0x52ffd6, 1}, // push 0x10ae6e0
    {0x52ffe7, 0}, // push 0x10345c0
    {0x5307d6, 1}, // push 0x10ae6e0
    {0x5307e7, 0}, // push 0x10345c0
    {0x530dcb, 1}, // push 0x10ae6e0
    {0x530ddc, 0}, // push 0x10345c0
    {0x5313cb, 1}, // push 0x10ae6e0
    {0x5313dc, 0}, // push 0x10345c0
    {0x531bb3, 1}, // push 0x10ae6e0
    {0x531bc4, 0}, // push 0x10345c0
    {0x5321bd, 1}, // push 0x10ae6e0
    {0x5321ce, 0}, // push 0x10345c0
    {0x5327ac, 1}, // push 0x10ae6e0
    {0x5327bd, 0}, // push 0x10345c0
    {0x532f5a, 1}, // push 0x10ae6e0
    {0x532f6b, 0}, // push 0x10345c0
    {0x5337ff, 1}, // push 0x10ae6e0
    {0x533810, 0}, // push 0x10345c0
    {0x54f57a, 0}, // mov al, byte ptr [ebx + edx*4 + 0x10345c0]
    {0x5b1b0d, 0}, // mov byte ptr [eax + esi*4 + 0x10345c0], dl
    {0x5b33a4, 0}, // mov byte ptr [eax + esi*4 + 0x10345c0], dl
    {0x5b3831, 0}, // mov byte ptr [eax + esi*4 + 0x10345c0], dl
    {0x5be005, 0}, // mov al, byte ptr [ebx + ecx*4 + 0x10345c0]
};

// The variable right after the route tables: its own address, not a table's end.
const core::relocate::Kept kKept[] = {
    {0x4cbfd2, 0x10aeeb0, 0x10aeeb0}, // mov dword ptr [0x10aeeb0], 0
    {0x4cc09f, 0x10aeeb0, 0x10aeeb0}, // mov eax, dword ptr [0x10aeeb0]
    {0x5d2d6b, 0x10aeeb0, 0x10aeeb0}, // inc dword ptr [0x10aeeb0]
    {0x5d300c, 0x10aeeb0, 0x10aeeb0}, // inc dword ptr [0x10aeeb0]
    {0x5d324c, 0x10aeeb0, 0x10aeeb0}, // inc dword ptr [0x10aeeb0]
};

// Each table's size in bytes with the new counts, in the order of kTables.
constexpr DWORD kNewSizes[] = {
    2000000, // route_paths (was 500000)
    8000, // route_figures (was 2000)
};

// The walks over route_figures end at its end: the new end with the new counts.
constexpr core::relocate::Growth kGrowths[] = {{1, 6000, true}};
constexpr core::relocate::GrownField kGrownFields[] = {
    {0x4e8b14, 0}, // cmp edi, 0x10aeeb0
    {0x4e8b33, 0}, // cmp ecx, 0x10aeeb0
};

// Numbers of the code: a count or a loop's bound (limit: only with the new counts), or the length of a clear.
constexpr core::relocate::Number kNumbers[] = {
    {0x416e5f, 4, true, 2000, 8000}, // figures: cmp edi, 0x7d0
    {0x42d18f, 4, true, 4000, 16000}, // buildings: push 0xfa0
    {0x42d289, 4, true, 4000, 16000}, // buildings: mov edi, 0xfa0
    {0x42d920, 4, true, 4000, 16000}, // buildings: cmp eax, 0xfa0
    {0x42d964, 4, true, 4000, 16000}, // buildings: cmp eax, 0xfa0
    {0x43ca72, 4, true, 2000, 8000}, // figures: cmp esi, 0x7d0
    {0x4a4438, 4, true, 2000, 8000}, // figures: cmp edi, 0x7d0
    {0x4af215, 4, true, 2000, 8000}, // figures: cmp esi, 0x7d0
    {0x4bc378, 4, true, 2000, 8000}, // figures: cmp esi, 0x7d0
    {0x4c9ece, 4, true, 2000, 8000}, // figures: cmp ebx, 0x7d0
    {0x4c9f86, 4, true, 2000, 8000}, // figures: cmp ebx, 0x7d0
    {0x4d6cde, 4, true, 2000, 8000}, // figures: cmp eax, 0x7d0
    {0x4e11ef, 4, true, 2000, 8000}, // figures: push 0x7d0
    {0x4e12f2, 4, true, 2000, 8000}, // figures: mov edi, 0x7d0
    {0x4e2647, 4, true, 2000, 8000}, // figures: cmp esi, 0x7d0
    {0x4e267d, 4, true, 1000, 4000}, // routes: cmp eax, 0x3e8
    {0x4e2e5f, 4, true, 2000, 8000}, // figures: cmp ebp, 0x7d0
    {0x4e3499, 4, true, 2000, 8000}, // figures: cmp esi, 0x7d0
    {0x4e4231, 4, true, 2000, 8000}, // figures: cmp esi, 0x7d0
    {0x4e8aa2, 4, false, 125000, 500000}, // routes: mov ecx, 0x1e848
    {0x4e8ab0, 4, false, 500, 2000}, // routes: mov ecx, 0x1f4
    {0x4e8ad6, 4, true, 2000, 8000}, // figures: cmp esi, 0x7d0
    {0x4eb47e, 4, true, 2000, 8000}, // figures: cmp esi, 0x7d0
    {0x4eb989, 4, true, 2000, 8000}, // figures: cmp edi, 0x7d0
    {0x4ebb2a, 4, true, 2000, 8000}, // figures: cmp esi, 0x7d0
    {0x505520, 4, true, 2000, 8000}, // figures: cmp esi, 0x7d0
    {0x505ca3, 4, true, 2000, 8000}, // figures: cmp esi, 0x7d0
    {0x505cab, 4, true, 2000, 8000}, // figures: cmp esi, 0x7d0
    {0x5209b5, 4, true, 2000, 8000}, // figures: cmp esi, 0x7d0
    {0x523a2c, 4, true, 2000, 8000}, // figures: cmp ebp, 0x7d0
    {0x523bee, 4, true, 2000, 8000}, // figures: cmp edi, 0x7d0
    {0x54c6dd, 4, true, 2000, 8000}, // figures: cmp esi, 0x7d0
    {0x54c95a, 4, true, 2000, 8000}, // figures: cmp esi, 0x7d0
    {0x54cea1, 4, true, 2000, 8000}, // figures: cmp ebp, 0x7d0
    {0x59b30b, 4, true, 2000, 8000}, // figures: cmp ebx, 0x7d0
    {0x59c008, 4, true, 2000, 8000}, // figures: cmp esi, 0x7d0
    {0x5d8b1e, 4, true, 2000, 8000}, // figures: cmp edi, 0x7d0
};

constexpr core::site::EnlargedTable kCounts[] = {
    {0x10345c0, 4000}, // route_paths
    {0x10ae6e0, 4000}, // route_figures
};
