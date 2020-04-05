
#ifndef COMMUNICATION_METHOD_H
#define COMMUNICATION_METHOD_H
#include <thrift/Thrift.h>
#include <sstream>
#include "MapDPersistentClient.h"
#include "UltraLight.h"
#include "gen-cpp/OmniSci.h"

#include <thrift/protocol/TBinaryProtocol.h>
#include <thrift/protocol/TJSONProtocol.h>
#include <thrift/transport/TBufferTransports.h>
#include <thrift/transport/TSocket.h>
#include "utilities/ODBCThriftClient.h"

using namespace Simba;
using namespace UltraLight;
using namespace ::apache::thrift;
using namespace ::apache::thrift::protocol;
using namespace ::apache::thrift::transport;

/*
 *  doMethodCall wraps all calls to OmniSciClient.  It is a friend
 *  of MapDPersistentClient.  The functor that is passed in is
 *  lambda function that takes no arguments, but which captures a
 *  the variables needed from the calling context.
 *  A pointer to MapDPersistentClient is passed in so that if the
 *  underlying connection has failed a re-connection attempt can be
 *  made.
 */
template <typename FUNCTOR_TYPE>
inline void doMethodCall(MapDPersistentClient* pC, FUNCTOR_TYPE functor) {
  int retry_count = 0;
  // The chance this will try to reconnect more than once is very small; the
  // case where
  // the connection has failed, the set_connection works, but by the time we
  // come around
  // to rerun the command the connection has dropped again.  However just in
  // case I've
  // added the loop counter which will force a throw.
  while (true) {
    std::stringstream e_stream;
    try {
      functor();
      break;
    } catch (TTransportException& ttE) {
      e_stream << "TTransportException caught Thrift connection, retry "
                  "connection. Error [";
      e_stream << ttE.what() << "]";
    } catch (TOmniSciException& tmE) {
      e_stream << "TOmniSciException caught Thrift connection, retry connection. "
                  "Error [";
      e_stream << tmE.error_msg << "]";
    } catch (TException& tE) {
      ULTHROW1(DIAG_GENERAL_ERROR, L"OMThriftException", w_converter(tE.what()));
    } catch (...) {
      ULTHROW1(DIAG_GENERAL_ERROR, L"OMThriftException", L"Unknown error");
    }
    if (retry_count++ >= 2)
      ULTHROW1(DIAG_GENERAL_ERROR, L"OMThriftException", w_converter(e_stream.str()));
    pC->m_log->LogWarning("",
                          __FILE__,
                          std::to_string(__LINE__).c_str(),
                          "Connection error attempting to reconnect. Details: %s",
                          e_stream.str().c_str());
    // If the connection isn't back set_connection will throw and end this loop.
    pC->set_connection();
    // connect will update the MapDPersistentClient member variable session id.
    // One of the arguments to this function (in the param pack) will be
    // reference to
    // this member variable - which will also 'see' the update.
    pC->connect();
  }
}
#endif  // COMMUNICATION_METHOD_H
