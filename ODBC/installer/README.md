
                                           HEAVY.AI ODBC Driver Installation Package



This package installs the HEAVY.AI ODBC driver and dependent software.  If required, the installer gives you the 
option of installing the Microsoft C Runtime Redistributable package.



To install:

	1.  Unzip the contents of this zip file into a scratch directory.  
	2.  Execute installer.exe.

  By default, the installer installs the directory into C:\Progam Files\HEAVY.AI\ODBC\, although you may select the "Browse" button to select an alternate path, or edit the path field manually.
	3.  If the appropriate c-runtime files/dll is missing, the installer executes the Microsoft C Runtime Redistributable package. 

Post Install:
	1. Add the ODBC Data Source Definitions via the ODBC Administrator.  This can be done via the Control Panel or execution of "odbcad32.exe" from the command prompt.  To configure the ODBC driver use the following connection data:
	
	DRIVER - HEAVYAIDriver (64-bit) HEAVYAIDriver32 (32-bit).
	HOST (SERVER) - Host name and port of the target machine in the format Host[:Port]. The port is 6274 unless 
               configured otherwise.
	UID - User name on the machine running the HEAVYDB server.
	PWD - Associated password for the above user.
	DATABASE - Database of the target system.

        [Optional attributes for the driver:]
	MAX_ROWS - Maximum rows fetched.  You may enter -1 for no row limit.
        PORT - Port of the server.  This may be specified separately from the host name.  If the host name
               is of the form "host:port", and the port attribute is also specified, the port attribute
               overrides the port setting in the host attribute.
               If no port is specified at all, the default is 6274.

For an example 64-bit connection string for "example.mapd.com":
	    
Driver=HEAVYAIDriver;Host=example.mapd.com:6274;UID=myUID;PWD=MyPassword;Database=mapd;Max_rows=100

For an example 32-bit connection string for "example.mapd.com":
	    
Driver=HEAVYAIDriver32;Server=example.mapd.com;Port=6274;UID=myUID;PWD=MyPassword;Database=mapd;Max_rows=-1
