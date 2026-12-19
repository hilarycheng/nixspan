# Optional prompt for a trusted local working tree. Source from Fish.
# Never cache branch or tracked changes across commands.
# Direct sourcing opts in once. The packaged launcher supplies its own default.
set -q NIXSPAN_GIT_PROMPT; or set -g NIXSPAN_GIT_PROMPT 1

function __nixspan_git_prompt
    # Avoid a Git process in ordinary directories. Recognise worktree files too.
    if not set -q GIT_DIR
        set -l dir "$PWD"
        while not test -e "$dir/.git"
            set -l parent (path dirname -- "$dir")
            test -n "$parent"; and test "$parent" != "$dir"; or return
            set dir "$parent"
        end
    end
    command -q git; or return

    # Read streaming records. Do not keep file names or the complete change list.
    set -l head
    set -l detached
    set -l mark
    set -l sync
    command git --no-optional-locks --no-pager -c core.fsmonitor=false status \
        --porcelain=v2 --branch --untracked-files=no --ignore-submodules=all --no-renames 2>/dev/null |
    while read -l record
        switch "$record"
            case '# branch.head *'
                set head (string replace '# branch.head ' '' -- "$record")
            case '# branch.oid *'
                set detached (string sub -s 14 -l 8 -- "$record")
            case '# branch.ab *'
                switch "$record"
                    case '# branch.ab +0 -0'
                        set sync '◦'
                    case '# branch.ab +0 -*'
                        set sync '↓'
                    case '# branch.ab +* -0'
                        set sync '↑'
                    case '*'
                        set sync '⥄'
                end
            case '1 *' '2 *' 'u *'
                set mark '⨯'
        end
    end
    test $pipestatus[1] -eq 0; and test -n "$head"; or return
    test "$head" = '(detached)'; and set head "$detached"
    test -n "$mark"; or set mark "$sync"
    printf ' on %s %s' "$head" "$mark"
end

function fish_prompt
    set -l last_status $status
    if test "$TERM" = dumb; or test -n "$NO_COLOR"
        printf '⋊> '
    else
        if test "$last_status" -eq 0
            set_color cyan
        else
            set_color red
        end
        printf '⋊> '
        set_color normal
    end
    printf '%s' (prompt_pwd)
    if test "$NIXSPAN_GIT_PROMPT" = 1
        __nixspan_git_prompt
    end
    printf ' '
end
