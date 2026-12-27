# Consume only the paths supplied by the Fish glob. Close every file
# before reading the next package, even on a failed or empty read.
BEGIN {
    kind = ENVIRON["NX_OMF_TYPE"]
    name = tolower(ENVIRON["NX_OMF_NAME"])
    text = tolower(ENVIRON["NX_OMF_TEXT"])
    RS = "\0"
}
{
    file = $0
    package = file
    sub(/^.*\//, "", package)
    if (tolower(package) !~ name)
        next
    type = "plugin"
    description = ""
    RS = "\n"
    while ((rc = getline line < file) > 0) {
        sub(/\r$/, "", line)
        if (line ~ /^type[ \t]*=/) {
            sub(/^[^=]*=[ \t]*/, "", line)
            type = line
        } else if (line ~ /^description[ \t]*=/) {
            sub(/^[^=]*=[ \t]*/, "", line)
            description = tolower(line)
        }
    }
    close(file)
    if (rc < 0)
        exit 1
    RS = "\0"
    if ((kind == "any" || kind == type) && (tolower(package) ~ text || description ~ text))
        print package
}
