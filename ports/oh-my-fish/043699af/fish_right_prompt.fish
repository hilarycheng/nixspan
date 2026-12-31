function fish_right_prompt
    set_color $fish_color_autosuggestion 2>/dev/null; or set_color 555
    status local-time 2>/dev/null; or date '+%H:%M:%S'
    set_color normal
end
