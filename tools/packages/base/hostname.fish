# GNU coreutils hostname lacks the short-name option used by OMF.
function hostname
    if test (count $argv) -eq 1; and contains -- "$argv[1]" -s --short
        set -l name (command hostname)
        or return $status
        string replace -r '[.].*$' '' -- "$name"
        return 0
    end
    command hostname $argv
end
