if functions -q fish_prompt; and functions -q __bobthefish_prompt_git; and not functions -q __nixspan_original_prompt
    functions -c fish_prompt __nixspan_original_prompt
    function fish_prompt
        set -lx NIXSPAN_PROMPT_POOL 1
        set -lx NIXSPAN_PROMPT_SHARED 1
        __nixspan_original_prompt
    end
end
