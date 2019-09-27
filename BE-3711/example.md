
```sql
DROP TABLE table1;
DROP TABLE table2;
DROP TABLE table3;
```


```sql
DROP USER user1;
```

# Starting from an empty database:

```
Current tables:  (empty)
```


```
Current users: admin
```

# Admin user:

```
omnisql> \privileges admin

User admin connected to database omnisci
Command privileges failed because admin root user has all privileges by default.
User admin disconnected from database omnisci

```

# Create a new test user

```sql
CREATE USER user1 (password = 'password', is_super = 'false');
```


```
omnisql> \privileges user1

User admin connected to database omnisci
ObjectName          ObjectType          PrivilegeType       Privileges          
---------------------------------------------------------------------------------

User admin disconnected from database omnisci

```

# Add tables and grant db-level access to new user

```sql
CREATE TABLE table1 (id INT, val BOOLEAN);
CREATE TABLE table2 (id INT, val BOOLEAN);
CREATE TABLE table3 (id INT, val BOOLEAN);
GRANT ACCESS ON DATABASE omnisci to user1;
GRANT SELECT ON DATABASE omnisci to user1;
```


```
Current tables: table1 table2 table3
```


```
Current users: admin user1
```


```py
[   TDBObject(objectName='omnisci', objectType=1, privs=[False, False, False, True], grantee='user1', privilegeObjectType=1),
    TDBObject(objectName='omnisci', objectType=1, privs=[False, False, True, False, False, False, False, False], grantee='user1', privilegeObjectType=2)]
```


```
omnisql> \privileges user1

User admin connected to database omnisci
ObjectName          ObjectType          PrivilegeType       Privileges          
---------------------------------------------------------------------------------
omnisci             database            database            login-access
omnisci             database            table               select

User admin disconnected from database omnisci

```

## Now grant UPDATE on table1 to user1

```sql
GRANT UPDATE ON TABLE table1 to user1;
```


```py
[   TDBObject(objectName='omnisci', objectType=1, privs=[False, False, False, True], grantee='user1', privilegeObjectType=1),
    TDBObject(objectName='table1', objectType=2, privs=[False, False, False, False, True, False, False, False], grantee='user1', privilegeObjectType=2),
    TDBObject(objectName='omnisci', objectType=1, privs=[False, False, True, False, False, False, False, False], grantee='user1', privilegeObjectType=2)]
```


```
omnisql> \privileges user1

User admin connected to database omnisci
ObjectName          ObjectType          PrivilegeType       Privileges          
---------------------------------------------------------------------------------
omnisci             database            database            login-access
omnisci             database            table               select
table1              table               table               update

User admin disconnected from database omnisci

```

## Now grant UPDATE on database to user1

```sql
GRANT UPDATE ON DATABASE omnisci to user1;
```


```py
[   TDBObject(objectName='omnisci', objectType=1, privs=[False, False, False, True], grantee='user1', privilegeObjectType=1),
    TDBObject(objectName='table1', objectType=2, privs=[False, False, False, False, True, False, False, False], grantee='user1', privilegeObjectType=2),
    TDBObject(objectName='omnisci', objectType=1, privs=[False, False, True, False, True, False, False, False], grantee='user1', privilegeObjectType=2)]
```


```
omnisql> \privileges user1

User admin connected to database omnisci
ObjectName          ObjectType          PrivilegeType       Privileges          
---------------------------------------------------------------------------------
omnisci             database            database            login-access
omnisci             database            table               select,update
table1              table               table               update

User admin disconnected from database omnisci

```

## Now grant ALTER on database to user1

```sql
GRANT ALTER ON DATABASE omnisci to user1;
```


```py
[   TDBObject(objectName='omnisci', objectType=1, privs=[False, False, False, True], grantee='user1', privilegeObjectType=1),
    TDBObject(objectName='table1', objectType=2, privs=[False, False, False, False, True, False, False, False], grantee='user1', privilegeObjectType=2),
    TDBObject(objectName='omnisci', objectType=1, privs=[False, False, True, False, True, False, False, True], grantee='user1', privilegeObjectType=2)]
```


```
omnisql> \privileges user1

User admin connected to database omnisci
ObjectName          ObjectType          PrivilegeType       Privileges          
---------------------------------------------------------------------------------
omnisci             database            database            login-access
omnisci             database            table               select,update,alter
table1              table               table               update

User admin disconnected from database omnisci

```

