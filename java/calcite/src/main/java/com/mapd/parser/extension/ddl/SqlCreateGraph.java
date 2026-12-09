package com.mapd.parser.extension.ddl;

import com.google.gson.annotations.Expose;

import org.apache.calcite.sql.SqlCreate;
import org.apache.calcite.sql.SqlKind;
import org.apache.calcite.sql.SqlNode;
import org.apache.calcite.sql.SqlOperator;
import org.apache.calcite.sql.SqlSpecialOperator;
import org.apache.calcite.sql.parser.SqlParserPos;

import java.util.List;

/** Parse tree for CREATE GRAPH. */
public class SqlCreateGraph extends SqlCreate implements JsonSerializableDdl {
  private static final SqlOperator OPERATOR =
          new SqlSpecialOperator("CREATE_GRAPH", SqlKind.OTHER_DDL);

  @Expose
  private String command;
  @Expose
  private String name;
  @Expose
  private boolean ifNotExists;
  @Expose
  private String sourceTable;
  @Expose
  private String sourceColumn;
  @Expose
  private String targetColumn;
  @Expose
  private String weightColumn;

  public SqlCreateGraph(final SqlParserPos pos,
          final boolean ifNotExists,
          final String name,
          final String sourceTable,
          final String sourceColumn,
          final String targetColumn,
          final String weightColumn) {
    super(OPERATOR, pos, false, ifNotExists);
    this.command = OPERATOR.getName();
    this.name = name;
    this.ifNotExists = ifNotExists;
    this.sourceTable = sourceTable;
    this.sourceColumn = sourceColumn;
    this.targetColumn = targetColumn;
    this.weightColumn = weightColumn;
  }

  @Override
  public List<SqlNode> getOperandList() {
    return null;
  }

  @Override
  public String toString() {
    return toJsonString();
  }
}
