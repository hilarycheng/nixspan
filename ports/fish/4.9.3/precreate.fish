if functions -q fish_prompt; and functions -q __bobthefish_prompt_git; and not functions -q __nixspan_original_prompt
    functions -c fish_prompt __nixspan_original_prompt
    set -g __nx_prompt_sequence 0
    function fish_prompt
        set -lx NIXSPAN_PROMPT_POOL 1
        set -lx NIXSPAN_PROMPT_DAEMON 0
        set -lx NIXSPAN_PROMPT_SHARED 0
        set -lx NIXSPAN_PROMPT_SEQUENCE 0
        set -lx NIXSPAN_PROMPT_DETAIL full
        if set -qgu nixspan_git_daemon; and test "$nixspan_git_daemon" = 1
            set -g __nx_prompt_sequence (math "$__nx_prompt_sequence + 1")
            set NIXSPAN_PROMPT_SEQUENCE $__nx_prompt_sequence
            if test "$theme_display_git_dirty" = no; and set -q theme_git_default_branches[1]
                set NIXSPAN_PROMPT_DETAIL brief
            end
            if set -qgu nixspan_shared_pool; and test "$nixspan_shared_pool" = 1
                set NIXSPAN_PROMPT_SHARED 1
            end
            set NIXSPAN_PROMPT_DAEMON 1
        end
        __nixspan_original_prompt
    end
end
