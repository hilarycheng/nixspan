function git_is_touched -d "Check tracked changes in the working tree and index"
    if set -q GIT_DIR; or not test -d .git
        git_is_worktree; or return 1
    end
    # A quiet diff can stop on the first edit without first reading every path.
    command git -c core.preloadIndex=false diff --no-ext-diff --quiet -- >/dev/null 2>&1
    switch $status
        case 1
            return 0
        case 0
            not command git diff-index --cached --quiet HEAD -- >/dev/null 2>&1
        case '*'
            return 1
    end
end
