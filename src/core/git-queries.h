#pragma once

static const WCHAR *const prompt_args[]={
    L"\"rev-parse\" \"--git-dir\"",
    L"\"config\" \"--bool\" \"bash.showDirtyState\"",
    L"\"diff\" \"--no-ext-diff\" \"--quiet\" \"--exit-code\"",
    L"\"diff\" \"--cached\" \"--no-ext-diff\" \"--quiet\" \"--exit-code\"",
    L"\"rev-parse\" \"--verify\" \"--quiet\" \"refs/stash\"",
    L"\"rev-list\" \"--left-right\" \"@{upstream}...HEAD\"",
    L"\"describe\" \"--tags\" \"--exact-match\"",
    L"\"symbolic-ref\" \"--quiet\" \"--short\" \"HEAD\"",
    L"\"config\" \"init.defaultBranch\"",
    L"\"rev-parse\" \"--show-prefix\"",
    L"\"rev-parse\" \"--show-toplevel\""
};
