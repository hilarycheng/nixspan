# Run in a fresh directory, with a private HOME and pinned test packages.
set -gx PATH /bin
set -gx GIT_CONFIG_NOSYSTEM 1
set -gx GIT_CONFIG_GLOBAL NUL
set -gx GIT_TERMINAL_PROMPT 0
set -gx GIT_AUTHOR_NAME 'Nixspan test'
set -gx GIT_AUTHOR_EMAIL 'test@example.invalid'
set -gx GIT_COMMITTER_NAME "$GIT_AUTHOR_NAME"
set -gx GIT_COMMITTER_EMAIL "$GIT_AUTHOR_EMAIL"
set -l here (pwd)
string match -q '*/'\u9999\u6e2f' git' "$here"; or exit 10
test (command -s git) = /bin/git; or exit 11
# Conflicting files must never select the Win32 program.
printf 'unused' >? git; and printf 'unused' >? git.exe; or exit 12
set -gx PATH "$here" /bin
command git --version | grep -E '^git version 2\.56\.1\.windows\.2$'
test (string join , $pipestatus) = 0,0; or exit 13
test (command -s git) = /bin/git; or exit 14
set -gx PATH /bin
command rm git git.exe; or exit 15
command git rev-parse --git-dir >/dev/null 2>&1
test $status -eq 128; or exit 16
command git init -q -b nixspan-smoke .; or exit 17
command git -C "$here" rev-parse --is-inside-work-tree | grep -Fx true
test (string join , $pipestatus) = 0,0; or exit 18
printf 'ignored file\n' >? .gitignore; or exit 19
set matches (printf '%s\n' 'ignored file' ''\u9999\u6e2f' file' | git check-ignore --stdin | cat)
test $status -eq 0; and test "$matches" = 'ignored file'; or exit 20
printf 'first\n' >? ''\u9999\u6e2f' file'; or exit 21
command git add -- .gitignore ''\u9999\u6e2f' file'; or exit 22
set -l message ''\u9999\u6e2f' & shell "quoted" /c/literal'
set -l detail '--work-tree=/c/literal'
command git commit -q -m "$message" -m "$detail"; or exit 23
set -l body (git log -1 --format=%b | string collect)
test "$body" = "$detail"; or exit 44
test (git log -1 --format=%s) = "$message"; or exit 24
set -l literal '/c/literal and "quotes" & one\\'
test (git -c "nixspan.sample=$literal" config --get nixspan.sample) = "$literal"; or exit 41
git --git-dir="$here/.git" rev-parse --is-bare-repository | grep -Fx false
test (string join , $pipestatus) = 0,0; or exit 42
set -l ignored (string repeat -N -n 8192 'ignored file'\n | command git check-ignore --stdin | wc -l)
test "$ignored" = 8192; or exit 43
test (git symbolic-ref --short HEAD) = nixspan-smoke; or exit 25
git diff --quiet --; or exit 26
echo PASS Git for Windows from Fish
if command -q ssh
    set -l ssh_version (command ssh -V 2>&1)
    test $status -eq 0; and string match -qr 'OpenSSH_for_Windows' -- $ssh_version; or exit 27
    printf 'Host fixture\n    HostName 127.0.0.1\n    Port 22123\n' >? ''\u9999\u6e2f' config'; or exit 45
    set -l config (command ssh -G -T -p 22124 -F "$here/"\u9999\u6e2f" config" fixture)
    test $status -eq 0; or exit 46
    # The Windows client emits CRLF. Keep the runtime's pipes byte-preserving.
    set config (string replace -r '\r$' '' -- $config)
    contains -- 'hostname 127.0.0.1' $config; or exit 46
    contains -- 'port 22124' $config; or exit 47
    echo PASS Windows OpenSSH client version and offline configuration
else
    echo SKIP Windows OpenSSH client unavailable
end

# Exercise the unmodified Oh My Fish default theme before and after a change.
set -g fish_function_path "$HOME/.config/fish/functions" $fish_function_path
source "$OMF_PATH/init.fish"; or exit 30
functions -q omf omf.command omf.version git_is_repo git_branch_name git_is_touched; or exit 31
contains -- "$OMF_PATH/pkg/omf" $omf_init_path; or exit 48
string match -rq '^//' -- $omf_init_path $fish_function_path; and exit 49
test (omf.command ls) = list; or exit 62
test (omf --version) = 'Oh My Fish version unknown'; or exit 63
test (git_branch_name) = nixspan-smoke; or exit 32
git_is_touched; and exit 33
set -l clean (fish_prompt | string collect)
string match -q '*⋊>*' -- "$clean"; and string match -q '*nixspan-smoke*' -- "$clean"; or exit 34
string match -q '*⨯*' -- "$clean"; and exit 35
printf 'second\n' >> ''\u9999\u6e2f' file'; or exit 36
git diff --quiet --
test $status -eq 1; or exit 37
git_is_touched; or exit 38
set -l dirty (fish_prompt | string collect)
string match -q '*nixspan-smoke*⨯*' -- "$dirty"; or exit 39
string match -qr '[0-9]{2}:[0-9]{2}:[0-9]{2}' -- (fish_right_prompt); or exit 40
echo PASS Oh My Fish default theme, branch and tracked changes

# The optional lightweight prompt uses one status stream, even below the repository root.
source "$NIXSPAN_PROMPT"; or exit 50
test (__nixspan_git_prompt) = ' on nixspan-smoke ⨯'; or exit 51
git add -- ''\u9999\u6e2f' file'; or exit 52
command mkdir ''\u5b50\u76ee\u9304' test'; and cd ''\u5b50\u76ee\u9304' test'; or exit 53
test (__nixspan_git_prompt) = ' on nixspan-smoke ⨯'; or exit 54
cd "$here"; or exit 55
git commit -q -m next; or exit 56
git branch base HEAD~1; and git branch -q --set-upstream-to=base; or exit 57
test (__nixspan_git_prompt) = ' on nixspan-smoke ↑'; or exit 58
git checkout -q --detach; or exit 59
set -l short (git rev-parse --short=8 HEAD)
test (__nixspan_git_prompt) = " on $short "; or exit 60
set -lx GIT_DIR "$here/nonexistent"
set -l failed (__nixspan_git_prompt)
test (count $failed) -eq 0; or exit 61
echo PASS Lightweight prompt, nested directory, staged changes, ahead, detached HEAD and invalid Git directory
exit 0
