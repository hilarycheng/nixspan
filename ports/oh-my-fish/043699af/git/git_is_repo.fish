function git_is_repo -d "Check for a non-bare repository"
    if not set -q GIT_DIR
        test -d .git; and return 0
        # Avoid starting Git outside a checkout. Ask Git about linked worktrees
        # and nested directories so it can apply its own discovery rules.
        set -l dir "$PWD"
        while not test -e "$dir/.git"
            set -l parent (path dirname -- "$dir")
            test -n "$parent"; and test "$parent" != "$dir"; or return 1
            set dir "$parent"
        end
    end
    set -l info (command git rev-parse --git-dir --is-bare-repository 2>/dev/null)
    and test "$info[2]" = false
end
