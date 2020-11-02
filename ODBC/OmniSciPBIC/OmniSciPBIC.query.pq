
// Use this file to write queries to test your data connector
let
    result = OmniSciPBIC.DataBase("omnisci"),
    omnisci_Database = result{[Name="omnisci",Kind="Database"]}[Data],
    d_Table = omnisci_Database{[Name="XXX_DWB_01_NET_DATA_CA",Kind="Table"]}[Data]
in
   Table.FirstN(d_Table, 5)
