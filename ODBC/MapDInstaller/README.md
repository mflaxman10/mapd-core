
                                           MapD ODBC Driver Installation Package



This package installs the MapD ODBC driver and dependent software.  If required, the installer gives you the 
option of installing the Microsoft C Runtime Redistributable package.



To install:

	1.  Unzip the contents of this zip file into a scratch directory.  
	2.  Execute setup.exe.

  By default, the installer installs the directory into C:\MapD\ODBC\bin, 
	    although you may select the "Browse"
button to select an alternate path, or just edit the path 
	    field manually.
	3.  

If the file c:\windows\system32\vcruntime140.dll is missing, the installer executes the Microsoft 
	    C Runtime 
Redistributable package. 

Once the driver is installed, you may add ODBC Data Source 
            Definitions via the ODBC Administrator.  This can be 
done via the Control Panel or execution of 
            "odbcad32.exe" from the command prompt.  

The MapD ODBC driver connects via the following required connection string attributes:
	
	DRIVER - MapDDriver (64-bit) MapDDriver32 (32-bit).
	HOST (SERVER) - Host name and port of the target machine in the format Host[:Port]. The port is 9091 unless 
               configured otherwise.
	UID - User name on the machine running MapD.
	PWD - Associated password for the above user.
	DATABASE - Database of the target system.

Here are optional attributes for the driver:

	MAX_ROWS - Maximum rows fetched.  You may enter -1 for no row limit.
        PORT - Port of the server.  This may be specified separately from the host name.  If the host name
               is of the form "host:port", and the port attribute is also specified, the port attribute
               overrides the port setting in the host attribute.
               If no port is specified at all, the default is 9091.

For an example 64-bit connection string for "example.mapd.com":
	    
Driver=MapDDriver;Host=example.mapd.com:9091;UID=myUID;PWD=MyPassword;Database=mapd;Max_rows=100

For an example 32-bit connection string for "example.mapd.com":
	    
Driver=MapDDriver32;Server=example.mapd.com;Port=9091;UID=myUID;PWD=MyPassword;Database=mapd;Max_rows=-1

For any questions or feedback, contact Ralph Loen at ralph@mapd.com.
