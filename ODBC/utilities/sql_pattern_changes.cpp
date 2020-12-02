#include "BadDefaultParamException.h"

#include <regex>
#include <string>
#include <vector>

namespace OmniSci_utils {
bool date_component_fn_translate(std::string& sql) {
  // Change for spotfire(BE-5395) which uses the sql functions year, month, day, hour,
  // minute and second to extract elements from a temporal type fields. Currently the back
  // end doesn't support these functions.A
  //
  // Commands like:
  // 'select YEAR(table_name.column_name) AS some_name FROM table_name;'
  // currently need to be converted to:
  // 'select extract(year from able_name.column_name) AS some_name FROM table_name;'
  static std::regex reg_ptn(R"###((DAY|YEAR|MonTH)\(((\w+\.*)+)\))###",
                            std::regex_constants::icase);
  std::smatch matches;
  bool found = std::regex_search(sql, matches, reg_ptn);
  if (found) {
    std::string replacement;
    replacement = "extract(" + matches[1].str() + " from " + matches[2].str() + ")";
    sql = std::regex_replace(sql, reg_ptn, replacement);
  }

  return found;
}

bool standardize_query(std::string& sql) {
  // replace all white space with a single space
  static const std::regex whiteNoise("\\s+");
  sql = std::regex_replace(sql, whiteNoise, " ");

  // Remove spaces before brackets so tha query like
  // query 'insert into tb1 (f1, f2, f3) values (v1, v2, v3)
  // becomes 'insert into tb1(f1, f2, f3) values(v1, v2, v3)
  static const std::regex spaceBeforeBracket(" \\(");
  sql = std::regex_replace(sql, spaceBeforeBracket, "(");

  // remove the space around commas to make spliting
  // field list or value lists (see above example) easier.
  static const std::regex spaceAroundComa("( , )|( ,)|(, )");
  sql = std::regex_replace(sql, spaceAroundComa, ",");

  // Get rid of trailing carriage returns
  static const std::regex carriageReturn("\r+$");
  sql = std::regex_replace(sql, carriageReturn, "");
  return true;
}
}  // namespace OmniSci_utils
