# The reader autoloads this file even for background suggestions. Keep the
# unconditional help option, and load the full provider on Tab or complete -C.
complete -c git -f -s h -l help -d 'Display manual of a Git command'

function __nixspan_complete_git
    source /usr/share/fish/completions/git.fish
    functions -q __fish_git_needs_command; or return 1
    # The provider now handles this request and all subsequent completions.
    complete -C (commandline -cp)
end

complete -c git -f -n 'not functions -q __fish_git_needs_command' -a '(__nixspan_complete_git)'
