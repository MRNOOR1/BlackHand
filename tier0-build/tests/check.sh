#!/bin/sh
# Tier 0 checks: repo structure and script syntax. Run from the repo root.
fail=0
err() { echo "FAIL: $*"; fail=1; }

for d in tier*-*/; do
    d=${d%/}
    [ -f "$d/README.md" ] || err "$d has no README.md"
    [ -d "$d/tests" ]     || err "$d has no tests/"
done

# Each tier number must appear exactly once.
dups=$(ls -d tier*-* | sed 's/^tier\([0-9]*\)-.*/\1/' | sort | uniq -d)
[ -z "$dups" ] || err "duplicate tier numbers: $dups"

# A Buildroot or kernel option set in two tiers means two owners; the later
# one wins silently in the merged config. Check both =val and "# ... is not set".
dups=$(sed -n \
    -e 's/^\(BR2_[A-Za-z0-9_]*\)=.*/\1/p' \
    -e 's/^# \(BR2_[A-Za-z0-9_]*\) is not set[[:space:]]*$/\1/p' \
    tier*/buildroot.fragment | sort | uniq -d)
[ -z "$dups" ] || err "Buildroot options set by more than one tier: $dups"
dups=$(sed -n \
    -e 's/^\(CONFIG_[A-Za-z0-9_]*\)=.*/\1/p' \
    -e 's/^# \(CONFIG_[A-Za-z0-9_]*\) is not set[[:space:]]*$/\1/p' \
    tier*/linux.fragment | sort | uniq -d)
[ -z "$dups" ] || err "kernel options set by more than one tier: $dups"
set -- tier*/busybox.fragment
if [ -f "$1" ]; then
    dups=$(sed -n \
        -e 's/^\(CONFIG_[A-Za-z0-9_]*\)=.*/\1/p' \
        -e 's/^# \(CONFIG_[A-Za-z0-9_]*\) is not set[[:space:]]*$/\1/p' \
        tier*/busybox.fragment | sort | uniq -d)
    [ -z "$dups" ] || err "BusyBox options set by more than one tier: $dups"
fi

# Stacked fragments/configs are concatenated; non-empty files must end with \n.
for f in tier*/*.fragment tier*/services.conf tier*/config.txt; do
    [ -f "$f" ] || continue
    [ -s "$f" ] || continue
    [ "$(tail -c 1 "$f" | wc -l)" -eq 1 ] || err "missing trailing newline: $f"
done

# Base dtparam= lines must precede dtoverlay= in every config.txt.
for f in tier*/config.txt; do
    [ -f "$f" ] || continue
    seen_overlay=0
    while IFS= read -r line || [ -n "$line" ]; do
        line=${line#"${line%%[![:space:]]*}"}
        case "$line" in
            dtoverlay=*) seen_overlay=1 ;;
            dtparam=*)
                if [ "$seen_overlay" -eq 1 ]; then
                    err "$f: dtparam= appears after dtoverlay="
                    break
                fi
                ;;
        esac
    done < "$f"
done

# Start-up scripts must not share a number.
dups=$(ls tier*/overlay/etc/init.d/ | grep '^S[0-9]' | cut -c1-3 | sort | uniq -d)
[ -z "$dups" ] || err "start-up scripts share a number: $dups"

for f in tier*/overlay/etc/init.d/* tier*/overlay/usr/bin/* tier*/tests/*.sh tier*/*.sh; do
    [ -f "$f" ] || continue
    IFS= read -r shebang < "$f" || shebang=""
    case "$shebang" in
        "#!"*bash*) bash -n "$f" || err "bash syntax: $f" ;;
        "#!"*sh*)   sh -n "$f"   || err "shell syntax: $f" ;;
        "#!"*)      ;;
        *)          sh -n "$f"   || err "shell syntax: $f" ;;
    esac
done

finder_dups=$(find tier[0-6]-* -name '* 2.*' -print)
[ -z "$finder_dups" ] || err "Finder duplicate files: $finder_dups"

[ "$fail" -eq 0 ] && echo "PASS: tier0 structure and script syntax"
exit "$fail"
