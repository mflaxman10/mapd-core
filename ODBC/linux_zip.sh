#!/bin/bash
source build/odbcversion.sh
tar_tgt=build/OmniSciInstall_${MAPD_ODBC_VERSION}.tar.gz
rm $tar_tgt
tar -cvzf $tar_tgt build/libOmniSciODBC.so DataAccessComponents/ErrorMessages/ Configuration/
