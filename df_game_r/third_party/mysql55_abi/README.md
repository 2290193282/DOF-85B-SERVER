# MySQL 5.5.27 client ABI headers

Pinned upstream: [mysql/mysql-server, mysql-5.5.27](https://github.com/mysql/mysql-server/tree/mysql-5.5.27/include).

The installed VM headers identify MySQL 5.1.73; the actual linked i386 `libmysqlclient.so.18` reports 5.5.27. The transaction status reader therefore uses this matching pinned header set rather than guessing a struct offset. `mysql_version.h` is generated from the upstream public-domain template; the other headers retain their upstream copyright and GPLv2 notices, with COPYING included.

Only the narrow native transaction/pin implementation includes these headers. It checks exact supported client version and pointer width at runtime. No fields or vtable entries were added to the recovered `MySQL` wrapper. Unknown clients fail closed; this does not upgrade the production database or replace its library.

Actual proof: `work/cn12-web-gm-20261001/mysql_legacy_pin_20261002_042816.json` (43 checks). The test verifies empty BEGIN with autocommit enabled, retained caller transaction/results, nested pins, and no reconnect/replay of locked-session DML after killing only its private test connection.
