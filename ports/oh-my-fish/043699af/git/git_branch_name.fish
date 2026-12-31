function git_branch_name -d "Get the current branch name"
    # Only use a regular symbolic HEAD. Git resolves worktrees and detached HEADs.
    if not set -q GIT_DIR; and test -f .git/HEAD; and not test -L .git/HEAD
        read -l -n 1024 head <.git/HEAD
        if string match -qr '^ref: refs/heads/[^[:cntrl:] ]+$' -- "$head"
            string sub -s 17 -- "$head"
            return
        end
    end
    git_is_repo; or return 1
    command git symbolic-ref --short HEAD 2>/dev/null
    or command git rev-parse --short HEAD 2>/dev/null
end
