#include "old_data/db/core/mysql.h"
#include "old_data/db/core/mysql_legacy_execution_pin.h"
#ifdef _WIN32
#include "third_party/windows_mysql.h"
#else
#include "third_party/mysql55_abi/mysql.h"
#endif

#include <limits>
#include <map>
#include <mutex>
#include <thread>

namespace {

struct Pin {
  MYSQL* handle;
  unsigned long connection;
  std::thread::id thread;
  my_bool reconnect;
  unsigned depth;
};

std::mutex pin_mutex;
std::map<const MySQL*, Pin> pins;


bool SupportedConnected(MYSQL* handle) {
#ifdef _WIN32
  const unsigned long expected_version=LIBMYSQL_VERSION_ID;
#else
  const unsigned long expected_version=MYSQL_VERSION_ID;
#endif
  return sizeof(void*) == 4u && mysql_get_client_version() == expected_version &&
      handle && handle->net.vio && handle->server_version &&
      handle->protocol_version == PROTOCOL_VERSION && handle->status == MYSQL_STATUS_READY &&
      mysql_thread_id(handle) != 0u;
}


bool Intact(MYSQL* handle, const Pin& pin) {
  return handle == pin.handle && pin.thread == std::this_thread::get_id() &&
      SupportedConnected(handle) && mysql_thread_id(handle) == pin.connection && !handle->reconnect;
}


}  // namespace

namespace mysql_legacy_execution_pin {


bool Active(const MySQL* database) {
  std::lock_guard<std::mutex> lock(pin_mutex);
  return pins.count(database) != 0u;
}


}  // namespace mysql_legacy_execution_pin


bool MySQL::QueryTransactionState(bool& active) const {
  active = false;
  MYSQL* handle = static_cast<MYSQL*>(mysql_handle_);
  if (!SupportedConnected(handle)) return false;
  active = (handle->server_status & SERVER_STATUS_IN_TRANS) != 0u;
  return true;
}


bool MySQL::BeginPinnedLegacyExecution() {
  std::lock_guard<std::mutex> lock(pin_mutex);
  MYSQL* handle = static_cast<MYSQL*>(mysql_handle_);
  std::map<const MySQL*, Pin>::iterator found = pins.find(this);
  if (found != pins.end()) {
    if (!Intact(handle, found->second) || found->second.depth == std::numeric_limits<unsigned>::max()) return false;
    ++found->second.depth;
    return true;
  }
  if (!SupportedConnected(handle)) return false;
  const my_bool previous = handle->reconnect;
  const my_bool disabled = 0;
  if (mysql_options(handle, MYSQL_OPT_RECONNECT, &disabled) != 0 || handle->reconnect) return false;
  Pin pin;
  pin.handle = handle;
  pin.connection = mysql_thread_id(handle);
  pin.thread = std::this_thread::get_id();
  pin.reconnect = previous;
  pin.depth = 1u;
  try {
    pins.insert(std::make_pair(this, pin));
  } catch (...) {
    (void)mysql_options(handle, MYSQL_OPT_RECONNECT, &previous);
    return false;
  }
  return true;
}


bool MySQL::LegacyExecutionPinIntact() const {
  std::lock_guard<std::mutex> lock(pin_mutex);
  const std::map<const MySQL*, Pin>::const_iterator found = pins.find(this);
  return found != pins.end() && Intact(static_cast<MYSQL*>(mysql_handle_), found->second);
}


bool MySQL::EndPinnedLegacyExecution() {
  std::lock_guard<std::mutex> lock(pin_mutex);
  std::map<const MySQL*, Pin>::iterator found = pins.find(this);
  if (found == pins.end() || found->second.thread != std::this_thread::get_id()) return false;
  const bool intact = Intact(static_cast<MYSQL*>(mysql_handle_), found->second);
  if (found->second.depth > 1u) {
    --found->second.depth;
    return intact;
  }
  const Pin pin = found->second;
  pins.erase(found);
  const bool same_handle = static_cast<MYSQL*>(mysql_handle_) == pin.handle;
  const bool restored = same_handle && mysql_options(pin.handle, MYSQL_OPT_RECONNECT, &pin.reconnect) == 0 &&
      pin.handle->reconnect == pin.reconnect;
  return intact && restored;
}


