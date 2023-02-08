
The files in this directory perform a number of functions designed to help the ee to oss migration/patch process.

This process can be thought of in three parts; firstly the EE repository needs to be processed removing all EE specific code for all of the commits that are to be patched, secondly the patch files need to be generated and then finally these patches need to be applied to an OSS repo.

There are two supporting scripts in this directory

        1. prepare_ee_repo [-i|-r|-d]

When used with the `-i (initialize) option the script copies itself and all required configurations to a directory heavydb-internal/../scripts, allowing all subsequent executions to be run outside of the git repository.  This step must be run first, prior to running any `git rebase` commands.

When used with the `-r` (resume) option, the script will remove all ee specific code from the original heavydb-internal repository.  It also provides some reporting of the current 'state' of the repository after these operations.  The intention is that the script should be run in this mode after each `git rebase --continue`

Lastly the script has -d  mode which reports on the divergence between the EE and OSS repositories.  This option should be used when the two repositories are at the same logical commit, but the EE specific code has been removed from the heavydb-internal repository.  A good time to run the command with this option would be immediately after its has been run a single time with the `-r` command

        2. os_ee_apply_patch

This script can be used to apply the patch files (generated from heavydb-internal) to heavydb.  Note at the moment the command to generate the patch files must be run manually.
