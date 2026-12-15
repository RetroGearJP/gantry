#
# common.sh - What the test scripts share (read by run-*.sh in the top folder of the repository; bash of MSYS2)
#
# The tests that compare with an expected output (run-host-test.sh and run-sd-test.sh) have their cases in groups. If
# the environment variable ONLY (names of groups, separated by commas) is empty, all groups are run; if not, the groups
# in ONLY and base. The output has a line "### <group>" for each group, and only the parts of the expected output for
# the groups that were run are compared. These scripts set the following before they call the functions:
#   TEST_GROUPS  the names of the groups, separated by spaces (without base)
#   EXPECTED     the file with the expected output
#   LAST         the file for the output
#   RUN_ARGS     the arguments of gantry for every case (an array)
#   normalize    a function that reads the output of gantry from the standard input, and replaces the values that
#                differ from run to run or from PC to PC with fixed text
# See test/README.md.
#
# Copyright (c) 2026 the Gantry authors
# SPDX-License-Identifier: MIT
#

. ./config.mk	# BOOTBAUD_DEFAULT, the default start speed

EXPECTED_BOOTBAUD=115200	# the default start speed for which the expected output was made

# Build gantry and put its path into GANTRY. Also makes the folder for the test output. Exits with code 2 if it fails
prepare_gantry ()
{
	make -s -C src/controller || exit 2
	mkdir -p build/test || exit 2
	GANTRY=$PWD/build/gantry.exe
	[ -x "$GANTRY" ] || GANTRY=$PWD/build/gantry
}

# 0 if the name $2 is in $1, a list of names separated by spaces
has_name ()
{
	case " $1 " in
	*" $2 "*)
		return 0
		;;
	esac
	return 1
}

# If $1, the first argument of the script, is --groups, print the names of the groups and exit. If ONLY has an unknown
# name, exit with code 2
start_groups ()
{
	if [ "${1:-}" = --groups ]; then
		echo "$TEST_GROUPS"
		exit 0
	fi

	local Name
	local IFS=,
	for Name in ${ONLY:-}; do
		if ! has_name "$TEST_GROUPS" "$Name"; then
			echo "Unknown group: $Name (groups: $TEST_GROUPS)"
			exit 2
		fi
	done
}

# Check whether the expected output may be written again (if $1 is --update). If not, exit with code 2
check_update ()
{
	[ "$1" = --update ] || return 0

	if [ -n "${ONLY:-}" ]; then
		echo "--update writes the whole expected output: do not give ONLY"
		exit 2
	fi
	if [ "$BOOTBAUD_DEFAULT" != "$EXPECTED_BOOTBAUD" ]; then
		echo "--update writes the expected output for a boot baud of $EXPECTED_BOOTBAUD; config.mk has" \
			"$BOOTBAUD_DEFAULT"
		exit 2
	fi
}

# Make a folder that is used only during the test, and put its path into WORK
make_work ()
{
	WORK=$(mktemp -d) || exit 2
	trap 'rm -rf "$WORK"' EXIT
}

# The start of a group: writes "### <group>" and returns 0 if the group is to be run, or returns 1. base is always run
group ()
{
	if [ "$1" != base ] && [ -n "${ONLY:-}" ] && ! has_name "${ONLY//,/ }" "$1"; then
		return 1
	fi
	echo "### $1"
}

# Run gantry in WORK (the arguments are added after RUN_ARGS)
gantry ()
{
	(cd "$WORK" && "$GANTRY" "${RUN_ARGS[@]}" "$@")
}

# One case: its name, and the arguments of gantry. Writes the output (passed through the function in FILTER, by default
# normalize) and the exit code
run ()
{
	local Name=$1
	shift
	echo "=== $Name"
	local Out
	Out=$(gantry "$@" 2>&1)
	local Result=$?
	printf '%s\n' "$Out" | "${FILTER:-normalize}"
	echo "exit $Result"
}

# The note about the selected groups for the result line
only_note ()
{
	[ -n "${ONLY:-}" ] && printf '; only %s' "$ONLY"
}

# Write only the parts of the expected output for the groups that were run
select_expected ()
{
	awk -v Only=",${ONLY:-}," '/^### / { Keep = (Only == ",," || $2 == "base" || index(Only, "," $2 ",") > 0) } Keep' \
		"$EXPECTED"
}

# Compare the output with the expected output and print the result line. Returns 0 if they are the same, and 1 if not.
# $1 says what was tested. If $2 is --update, the expected output is written again instead, and the script ends. The
# script also ends without comparing if the default start speed is not the one of the expected output
compare_output ()
{
	if [ "${2:-}" = --update ]; then
		cp "$LAST" "$EXPECTED"
		echo "Wrote $EXPECTED"
		exit 0
	fi

	local What
	What=$1$(only_note)
	if [ "$BOOTBAUD_DEFAULT" != "$EXPECTED_BOOTBAUD" ]; then
		echo "NOT COMPARED ($What: the expected output is for a boot baud of" \
			"$EXPECTED_BOOTBAUD, config.mk has $BOOTBAUD_DEFAULT; the output is in $LAST)"
		exit 0
	fi

	if select_expected | diff -u --label "$EXPECTED" --label "$LAST" - "$LAST"; then
		echo "PASS ($What)"
		return 0
	fi
	echo "FAIL ($What; the output is in $LAST)"
	return 1
}
