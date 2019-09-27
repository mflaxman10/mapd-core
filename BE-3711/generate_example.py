#!/usr/bin/env python3

"""
Using this script:
Python 3 is required.
- Generate thrift bindings
  - I do this in project directory, output goes to ./gen-py
  - https://pymapd.readthedocs.io/en/latest/contributing.html#updating-apache-thrift-bindings
- Set Python path so the generated thrift modules can be found.
  - export PYTHONPATH="$HOME/dev/omniscidb-internal/gen-py:$PYTHONPATH"
- ./generate_example > out.md
  - render in VSCode if you desire pretty printed version.
"""

import pprint
import subprocess
import unittest
import time
import os
from collections import defaultdict
from omnisci.mapd import ttypes
from omnisci.mapd import MapD
from thrift.transport import TTransport
from thrift.transport import THttpClient
from thrift.transport import TSocket
from thrift.protocol import TJSONProtocol
from thrift.protocol import TBinaryProtocol

pp = pprint.PrettyPrinter(indent=4)

VERBOSE = False
OMNISCIDB_ROOT = os.path.join(os.environ["HOME"], "dev", "omniscidb-internal")

def mkdown_print_code(lines, style=""):
    if not isinstance(lines, list):
        lines = [lines]

    print("")
    print("```" + style)
    for l in lines:
        print(l)
    print("```")
    print("")


class OmniTest(object):
    def __init__(self):
        db_name = 'omnisci'
        user_name = 'admin'
        passwd = 'HyperInteractive'
        hostname = 'localhost'
        portno = 6274

        self.client = self.get_client(hostname, portno, False)
        self.session = self.client.connect(user_name, passwd, db_name)

    def get_client(self, host_or_uri, port, http):
        if http:
            self.transport = THttpClient.THttpClient(host_or_uri)
            self.protocol = TJSONProtocol.TJSONProtocol(self.transport)
        else:
            socket = TSocket.TSocket(host_or_uri, port)
            self.transport = TTransport.TBufferedTransport(socket)
            self.protocol = TBinaryProtocol.TBinaryProtocol(self.transport)

        client = MapD.Client(self.protocol)
        self.transport.open()
        return client

    def exec_sql(self, sql, print_stmt=False):
        try:
            if not isinstance(sql, list):
                sql = [sql]
            if (print_stmt):
                mkdown_print_code(sql, style='sql')
                for stmt in sql:
                    self.client.sql_execute(
                        self.session, stmt, True, "", -1, -1)
        except:
            if VERBOSE:
                print('ignoring exception')

    def print_tables(self):
        tables = self.client.get_physical_tables(self.session)
        tables_str = " ".join(tables) if len(tables) else " (empty)"
        mkdown_print_code("Current tables: " + tables_str)

    def print_users(self):
        users = self.client.get_users(self.session)
        users_str = " ".join(users) if len(users) else " (empty)"
        mkdown_print_code("Current users: " + users_str)

    def add_table(self, name):
        q = "CREATE TABLE {} (id INT, val BOOLEAN);".format(name)
        print(q)
        self.exec_sql(q)

    def drop_all_tables(self):
        tables = self.client.get_physical_tables(self.session)
        if VERBOSE:
            print("Dropping {} tables...".format(len(tables)))
        stmts = []
        for t in tables:
            q = "DROP TABLE {};".format(t)
            stmts.append(q)
        self.exec_sql(stmts, print_stmt=True)

    def drop_all_users(self):
        users = self.client.get_users(self.session)
        if VERBOSE:
            print("Dropping {} users...".format(len(users)-1))
        stmts = []
        for u in users:
            if u == 'admin':
                continue
            q = "DROP USER {};".format(u)
            stmts.append(q)
        self.exec_sql(stmts, print_stmt=True)

    def create_test_case(self):
        init_stmts = [
            "CREATE USER test (password = 'password', is_super = 'false');",
            "CREATE TABLE test1 (id INT, val BOOLEAN);",
            "GRANT ACCESS ON DATABASE omnisci to test;",
            "GRANT SELECT ON DATABASE omnisci to test;",
            # "GRANT UPDATE ON DATABASE omnisci to test;",
            # "GRANT SELECT ON TABLE test1 to test;"
        ]

        for s in init_stmts:
            self.exec_sql(s)

    def show_privs(self, user):
        privs = self.client.get_db_objects_for_grantee(self.session, user)
        mkdown_print_code(pp.pformat(privs), style="py")

    def show_omnisql_output(self, user="test"):
        cmd = [os.path.join(OMNISCIDB_ROOT, "build", "bin", "omnisql")]
        cmd += ['-p', 'HyperInteractive']
        input = "\privileges {}\n".format(user)
        out_lines = []
        out_lines.append("omnisql> " + input)
        result = subprocess.run(
            cmd, stderr=subprocess.STDOUT, stdout=subprocess.PIPE, input=input.encode('utf-8'))
        out_lines.append(result.stdout.decode('utf-8'))
        # out_lines.append(result.stderr.decode('utf-8'))
        mkdown_print_code(out_lines)


ot = OmniTest()
ot.drop_all_tables()
ot.drop_all_users()
print("# Starting from an empty database:")
ot.print_tables()
ot.print_users()

print("# Admin user:")
ot.show_omnisql_output('admin')

print("# Create a new test user")
ot.exec_sql(
    "CREATE USER user1 (password = 'password', is_super = 'false');", print_stmt=True)
ot.show_omnisql_output('user1')

print("# Add tables and grant db-level access to new user")
stmts = [
    "CREATE TABLE table1 (id INT, val BOOLEAN);",
    "CREATE TABLE table2 (id INT, val BOOLEAN);",
    "CREATE TABLE table3 (id INT, val BOOLEAN);",
    "GRANT ACCESS ON DATABASE omnisci to user1;",
    "GRANT SELECT ON DATABASE omnisci to user1;",
]
ot.exec_sql(stmts, print_stmt=True)
ot.print_tables()
ot.print_users()
ot.show_privs('user1')
ot.show_omnisql_output('user1')

print("## Now grant UPDATE on table1 to user1")
stmts = [
    "GRANT UPDATE ON TABLE table1 to user1;",
]
ot.exec_sql(stmts, print_stmt=True)
ot.show_privs('user1')
ot.show_omnisql_output('user1')

print("## Now grant UPDATE on database to user1")
stmts = [
    "GRANT UPDATE ON DATABASE omnisci to user1;",
]
ot.exec_sql(stmts, print_stmt=True)
ot.show_privs('user1')
ot.show_omnisql_output('user1')

print("## Now grant ALTER on database to user1")
stmts = [
    "GRANT ALTER ON DATABASE omnisci to user1;",
]
ot.exec_sql(stmts, print_stmt=True)
ot.show_privs('user1')
ot.show_omnisql_output('user1')
