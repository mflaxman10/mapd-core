/*
 * Copyright 2022 HEAVY.AI, Inc.
 *
 * Licensed under the Apache License, Version 2.0 (the "License");
 * you may not use this file except in compliance with the License.
 * You may obtain a copy of the License at
 *
 *     http://www.apache.org/licenses/LICENSE-2.0
 *
 * Unless required by applicable law or agreed to in writing, software
 * distributed under the License is distributed on an "AS IS" BASIS,
 * WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
 * See the License for the specific language governing permissions and
 * limitations under the License.
 */

#if _WIN32
#include <Windows.h>
#endif
#include <sql.h>
#include <sqlext.h>
#include <sqltypes.h>
#include <boost/program_options.hpp>
#include "connection_utilities.h"
namespace po = boost::program_options;

bool process_args(int argc, char* argv[], po::variables_map& vm) {
  try {
    po::options_description desc("configuration_test options");

    desc.add_options()("dsn", po::wvalue<std::string>()->default_value("OmniSci"));

    po::parse_command_line(argc, argv, desc);

    po::store(po::parse_command_line(argc, argv, desc), vm);

    po::notify(vm);
  } catch (const po::error& ex) {
    std::cerr << ex.what() << std::endl;
    return false;
  } catch (...) {
    std::cerr << "Unidentified error detected." << std::endl;
    return false;
  }
  return true;
}

int main(int argc, char* argv[]) {
  po::variables_map vm;
  if (!process_args(argc, argv, vm))
    return false;

  std::string tmp = vm["dsn"].as<std::string>();
  std::wstring dsn(tmp.begin(), tmp.end());
  DSN_connection dr_conn(dsn);
  std::cout << "Connecting to DSN [" << tmp << "]\n";
  while (true) {
    std::string line;
    std::cout << "SQL:>";
    getline(std::cin, line);
    if (line == "\\q")
      break;
    std::wstring wline(line.begin(), line.end());
    Local_Handle hstmt(SQL_HANDLE_STMT);
    hstmt.allocate(dr_conn.get_connection());
    RETCODE rc = SQLExecDirect(hstmt, const_cast<SQLWCHAR*>(wline.c_str()), SQL_NTS);
    TEST_AND_THROW(rc, hstmt, SQL_SUCCESS, SQL_SUCCESS_WITH_INFO);
    std::cout << line << std::endl;
  }

  std::cout << "out\n";
  return 0;
}
