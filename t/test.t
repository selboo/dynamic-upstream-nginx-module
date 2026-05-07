# vim:set ft= ts=4 sw=4 et fdm=marker:
#
# 覆盖 ngx_lua_upstream 12 个 API 的端到端测试。
# 每个 block 独立的 http_config，互不串味。
#   t/test.t
#   主测试文件，覆盖当前新增/修复过的核心 Lua API 行为：
#   - 查询类：get_upstreams、get_servers、get_primary_peers、get_backup_peers
#   - 修改 peer：set_peer_down、set_peer_weight、set_peer_max_fails、set_peer_max_conns、set_peer_fail_timeout
#   - 动态配置层：add_server、remove_server
#   - 动态运行层：add_peer、remove_peer
#   - 错误路径：重复添加、未先 add_server、负数/0 参数、最后一个 server/peer 保护
#   - backup 链：添加 backup peer、首次创建 backup 链
#   - zone upstream：确认所有写接口返回不支持

use Test::Nginx::Socket::Lua;

repeat_each(1);

plan tests => repeat_each() * (blocks() * 3);

no_long_string();
no_shuffle();

run_tests();

__DATA__

=== TEST 1: get_upstreams 按注册顺序列出所有 upstream
--- http_config
    upstream foo {
        server 127.0.0.1:12354;
    }
    upstream bar {
        server 127.0.0.1:12355;
    }
--- config
    location = /t {
        content_by_lua_block {
            local upstream = require "ngx.dynamic_upstream"
            for _, u in ipairs(upstream.get_upstreams()) do
                ngx.say(u)
            end
        }
    }
--- request
GET /t
--- response_body
foo
bar
--- no_error_log
[error]



=== TEST 2: get_servers 返回 addr/weight/max_fails/fail_timeout/max_conns
--- http_config
    upstream foo {
        server 127.0.0.1:12354 weight=2 max_fails=3 fail_timeout=20;
        server 127.0.0.1:12355;
    }
--- config
    location = /t {
        content_by_lua_block {
            local upstream = require "ngx.dynamic_upstream"
            local srvs = upstream.get_servers("foo")
            for _, s in ipairs(srvs) do
                ngx.say(string.format(
                    "addr=%s weight=%d max_fails=%d fail_timeout=%d max_conns=%d backup=%s down=%s",
                    s.addr, s.weight, s.max_fails, s.fail_timeout,
                    s.max_conns or 0,
                    tostring(s.backup or false),
                    tostring(s.down or false)))
            end
        }
    }
--- request
GET /t
--- response_body
addr=127.0.0.1:12354 weight=2 max_fails=3 fail_timeout=20 max_conns=0 backup=false down=false
addr=127.0.0.1:12355 weight=1 max_fails=1 fail_timeout=10 max_conns=0 backup=false down=false
--- no_error_log
[error]



=== TEST 3: get_servers 显示 backup/down 标志
--- http_config
    upstream foo {
        server 127.0.0.1:12354;
        server 127.0.0.1:12355 down;
        server 127.0.0.1:12356 backup;
    }
--- config
    location = /t {
        content_by_lua_block {
            local upstream = require "ngx.dynamic_upstream"
            local srvs = upstream.get_servers("foo")
            for _, s in ipairs(srvs) do
                ngx.say(string.format("%s backup=%s down=%s",
                    s.addr,
                    tostring(s.backup or false),
                    tostring(s.down or false)))
            end
        }
    }
--- request
GET /t
--- response_body
127.0.0.1:12354 backup=false down=false
127.0.0.1:12355 backup=false down=true
127.0.0.1:12356 backup=true down=false
--- no_error_log
[error]



=== TEST 4: get_servers 针对不存在的 upstream 返回 nil + "upstream not found"
--- http_config
    upstream foo {
        server 127.0.0.1:12354;
    }
--- config
    location = /t {
        content_by_lua_block {
            local upstream = require "ngx.dynamic_upstream"
            local srvs, err = upstream.get_servers("not_exist")
            ngx.say("srvs=", tostring(srvs), " err=", err)
        }
    }
--- request
GET /t
--- response_body
srvs=nil err=upstream not found
--- no_error_log
[error]



=== TEST 5: get_primary_peers 返回 id/name/weight
--- http_config
    upstream foo {
        server 127.0.0.1:12354 weight=3;
        server 127.0.0.1:12355 weight=5;
    }
--- config
    location = /t {
        content_by_lua_block {
            local upstream = require "ngx.dynamic_upstream"
            local peers = upstream.get_primary_peers("foo")
            for _, p in ipairs(peers) do
                ngx.say(string.format("id=%d name=%s weight=%d max_fails=%d fail_timeout=%d",
                    p.id, p.name, p.weight, p.max_fails, p.fail_timeout))
            end
        }
    }
--- request
GET /t
--- response_body
id=0 name=127.0.0.1:12354 weight=3 max_fails=1 fail_timeout=10
id=1 name=127.0.0.1:12355 weight=5 max_fails=1 fail_timeout=10
--- no_error_log
[error]



=== TEST 6: get_backup_peers 返回 backup 链
--- http_config
    upstream foo {
        server 127.0.0.1:12354;
        server 127.0.0.1:12355 backup;
        server 127.0.0.1:12356 backup;
    }
--- config
    location = /t {
        content_by_lua_block {
            local upstream = require "ngx.dynamic_upstream"
            local peers = upstream.get_backup_peers("foo")
            for _, p in ipairs(peers) do
                ngx.say(string.format("id=%d name=%s", p.id, p.name))
            end
        }
    }
--- request
GET /t
--- response_body
id=0 name=127.0.0.1:12355
id=1 name=127.0.0.1:12356
--- no_error_log
[error]



=== TEST 7: set_peer_down 把 primary peer 打下再起回
--- http_config
    upstream foo {
        server 127.0.0.1:12354;
        server 127.0.0.1:12355;
    }
--- config
    location = /t {
        content_by_lua_block {
            local upstream = require "ngx.dynamic_upstream"
            local ok, err = upstream.set_peer_down("foo", false, 0, true)
            ngx.say("down_ok=", tostring(ok))
            local peers = upstream.get_primary_peers("foo")
            ngx.say("peer0.down=", tostring(peers[1].down or false))

            ok, err = upstream.set_peer_down("foo", false, 0, false)
            ngx.say("up_ok=", tostring(ok))
            peers = upstream.get_primary_peers("foo")
            ngx.say("peer0.down=", tostring(peers[1].down or false))
        }
    }
--- request
GET /t
--- response_body
down_ok=true
peer0.down=true
up_ok=true
peer0.down=false
--- no_error_log
[error]



=== TEST 8: set_peer_weight 成功修改 primary peer 权重
--- http_config
    upstream foo {
        server 127.0.0.1:12354 weight=1;
        server 127.0.0.1:12355 weight=1;
    }
--- config
    location = /t {
        content_by_lua_block {
            local upstream = require "ngx.dynamic_upstream"
            local ret, err = upstream.set_peer_weight("foo", false, 0, 7)
            ngx.say("ret=", tostring(ret), " err=", tostring(err))
            local peers = upstream.get_primary_peers("foo")
            ngx.say("peer0.weight=", peers[1].weight)
        }
    }
--- request
GET /t
--- response_body
ret=7 err=nil
peer0.weight=7
--- no_error_log
[error]



=== TEST 9: set_peer_weight 传 0 返回 "must be greater than 0"
--- http_config
    upstream foo {
        server 127.0.0.1:12354;
        server 127.0.0.1:12355;
    }
--- config
    location = /t {
        content_by_lua_block {
            local upstream = require "ngx.dynamic_upstream"
            local ret, err = upstream.set_peer_weight("foo", false, 0, 0)
            ngx.say("ret=", tostring(ret), " err=", err)
        }
    }
--- request
GET /t
--- response_body
ret=nil err=must be greater than 0
--- no_error_log
[error]



=== TEST 10: set_peer_max_fails 成功修改 max_fails
--- http_config
    upstream foo {
        server 127.0.0.1:12354;
        server 127.0.0.1:12355;
    }
--- config
    location = /t {
        content_by_lua_block {
            local upstream = require "ngx.dynamic_upstream"
            local ret = upstream.set_peer_max_fails("foo", false, 1, 9)
            ngx.say("ret=", tostring(ret))
            local peers = upstream.get_primary_peers("foo")
            ngx.say("peer1.max_fails=", peers[2].max_fails)
        }
    }
--- request
GET /t
--- response_body
ret=9
peer1.max_fails=9
--- no_error_log
[error]



=== TEST 11: set_peer_fail_timeout 成功修改 fail_timeout
--- http_config
    upstream foo {
        server 127.0.0.1:12354;
        server 127.0.0.1:12355;
    }
--- config
    location = /t {
        content_by_lua_block {
            local upstream = require "ngx.dynamic_upstream"
            local ret = upstream.set_peer_fail_timeout("foo", false, 0, 42)
            ngx.say("ret=", tostring(ret))
            local peers = upstream.get_primary_peers("foo")
            ngx.say("peer0.fail_timeout=", peers[1].fail_timeout)
        }
    }
--- request
GET /t
--- response_body
ret=42
peer0.fail_timeout=42
--- no_error_log
[error]



=== TEST 11b: set_peer_max_conns 成功修改 max_conns
--- http_config
    upstream foo {
        server 127.0.0.1:12354;
        server 127.0.0.1:12355;
    }
--- config
    location = /t {
        content_by_lua_block {
            local upstream = require "ngx.dynamic_upstream"
            local ret = upstream.set_peer_max_conns("foo", false, 0, 50)
            ngx.say("ret=", tostring(ret))
            local peers = upstream.get_primary_peers("foo")
            ngx.say("peer0.max_conns=", peers[1].max_conns)
        }
    }
--- request
GET /t
--- response_body
ret=50
peer0.max_conns=50
--- no_error_log
[error]



=== TEST 12: add_server 成功追加到 servers 数组
--- http_config
    upstream foo {
        server 127.0.0.1:12354;
        server 127.0.0.1:12355;
    }
--- config
    location = /t {
        content_by_lua_block {
            local upstream = require "ngx.dynamic_upstream"
            local ok, err = upstream.add_server("foo", "127.0.0.1:12399", 4, 2, 30, false)
            ngx.say("ok=", tostring(ok), " err=", tostring(err))
            local srvs = upstream.get_servers("foo")
            ngx.say("count=", #srvs)
            local last = srvs[#srvs]
            ngx.say(string.format("last addr=%s weight=%d max_fails=%d fail_timeout=%d",
                last.addr, last.weight, last.max_fails, last.fail_timeout))
        }
    }
--- request
GET /t
--- response_body
ok=true err=nil
count=3
last addr=127.0.0.1:12399 weight=4 max_fails=2 fail_timeout=30
--- no_error_log
[error]



=== TEST 13: add_server 重复添加同一地址返回 "server already exists"
--- http_config
    upstream foo {
        server 127.0.0.1:12354;
        server 127.0.0.1:12355;
    }
--- config
    location = /t {
        content_by_lua_block {
            local upstream = require "ngx.dynamic_upstream"
            local ok, err = upstream.add_server("foo", "127.0.0.1:12354", 1, 1, 10, false)
            ngx.say("ok=", tostring(ok), " err=", err)
        }
    }
--- request
GET /t
--- response_body
ok=nil err=server already exists
--- no_error_log
[error]



=== TEST 14: add_peer 没有先 add_server 会返回 "peer not found in servers"
--- http_config
    upstream foo {
        server 127.0.0.1:12354;
        server 127.0.0.1:12355;
    }
--- config
    location = /t {
        content_by_lua_block {
            local upstream = require "ngx.dynamic_upstream"
            local ok, err = upstream.add_peer("foo", "127.0.0.1:12399")
            ngx.say("ok=", tostring(ok))
            ngx.say("err=", err)
        }
    }
--- request
GET /t
--- response_body
ok=nil
err=peer not found in servers
--- no_error_log
[error]



=== TEST 15: add_server + add_peer 把新节点真实挂到运行时链
--- http_config
    upstream foo {
        server 127.0.0.1:12354;
        server 127.0.0.1:12355;
    }
--- config
    location = /t {
        content_by_lua_block {
            local upstream = require "ngx.dynamic_upstream"
            local ok, err = upstream.add_server("foo", "127.0.0.1:12399", 2, 1, 10, false)
            ngx.say("add_server=", tostring(ok), " err=", tostring(err))

            ok, err = upstream.add_peer("foo", "127.0.0.1:12399")
            ngx.say("add_peer=", tostring(ok), " err=", tostring(err))

            local peers = upstream.get_primary_peers("foo")
            for _, p in ipairs(peers) do
                ngx.say(string.format("id=%d name=%s weight=%d", p.id, p.name, p.weight))
            end
        }
    }
--- request
GET /t
--- response_body
add_server=true err=nil
add_peer=true err=nil
id=0 name=127.0.0.1:12354 weight=1
id=1 name=127.0.0.1:12355 weight=1
id=2 name=127.0.0.1:12399 weight=2
--- no_error_log
[error]



=== TEST 16: add_peer 对已存在的 peer 返回 "peer already exists"
--- http_config
    upstream foo {
        server 127.0.0.1:12354;
        server 127.0.0.1:12355;
    }
--- config
    location = /t {
        content_by_lua_block {
            local upstream = require "ngx.dynamic_upstream"
            upstream.add_server("foo", "127.0.0.1:12399", 1, 1, 10, false)
            local ok, err = upstream.add_peer("foo", "127.0.0.1:12399")
            ngx.say("first=", tostring(ok))

            ok, err = upstream.add_peer("foo", "127.0.0.1:12399")
            ngx.say("second=", tostring(ok))
            ngx.say("err=", err)
        }
    }
--- request
GET /t
--- response_body
first=true
second=nil
err=peer already exists
--- no_error_log
[error]



=== TEST 17: remove_peer 从运行时链中剥掉一个 peer
--- http_config
    upstream foo {
        server 127.0.0.1:12354;
        server 127.0.0.1:12355;
        server 127.0.0.1:12356;
    }
--- config
    location = /t {
        content_by_lua_block {
            local upstream = require "ngx.dynamic_upstream"
            local ok, err = upstream.remove_peer("foo", "127.0.0.1:12355")
            ngx.say("remove_peer=", tostring(ok), " err=", tostring(err))
            local peers = upstream.get_primary_peers("foo")
            for _, p in ipairs(peers) do
                ngx.say(p.name)
            end
        }
    }
--- request
GET /t
--- response_body
remove_peer=true err=nil
127.0.0.1:12354
127.0.0.1:12356
--- no_error_log
[error]



=== TEST 18: remove_server 把配置层 server 数组缩短
--- http_config
    upstream foo {
        server 127.0.0.1:12354;
        server 127.0.0.1:12355;
        server 127.0.0.1:12356;
    }
--- config
    location = /t {
        content_by_lua_block {
            local upstream = require "ngx.dynamic_upstream"
            local ok, err = upstream.remove_server("foo", "127.0.0.1:12355")
            ngx.say("remove_server=", tostring(ok), " err=", tostring(err))
            local srvs = upstream.get_servers("foo")
            for _, s in ipairs(srvs) do
                ngx.say(s.addr)
            end
        }
    }
--- request
GET /t
--- response_body
remove_server=true err=nil
127.0.0.1:12354
127.0.0.1:12356
--- no_error_log
[error]



=== TEST 19: remove_server 保护最后一个 server
--- http_config
    upstream foo {
        server 127.0.0.1:12354;
    }
--- config
    location = /t {
        content_by_lua_block {
            local upstream = require "ngx.dynamic_upstream"
            local ok, err = upstream.remove_server("foo", "127.0.0.1:12354")
            ngx.say("ok=", tostring(ok), " err=", err)
        }
    }
--- request
GET /t
--- response_body
ok=nil err=last server cannot be removed
--- no_error_log
[error]



=== TEST 20: remove_peer 保护最后一个 peer
--- http_config
    upstream foo {
        server 127.0.0.1:12354;
    }
--- config
    location = /t {
        content_by_lua_block {
            local upstream = require "ngx.dynamic_upstream"
            local ok, err = upstream.remove_peer("foo", "127.0.0.1:12354")
            ngx.say("ok=", tostring(ok), " err=", err)
        }
    }
--- request
GET /t
--- response_body
ok=nil err=last peer cannot be removed
--- no_error_log
[error]



=== TEST 21: add_server + add_peer 添加 backup 节点
--- http_config
    upstream foo {
        server 127.0.0.1:12354;
        server 127.0.0.1:12355 backup;
    }
--- config
    location = /t {
        content_by_lua_block {
            local upstream = require "ngx.dynamic_upstream"
            local ok, err = upstream.add_server("foo", "127.0.0.1:12399", 1, 1, 10, true)
            ngx.say("add_server=", tostring(ok), " err=", tostring(err))

            ok, err = upstream.add_peer("foo", "127.0.0.1:12399")
            ngx.say("add_peer=", tostring(ok), " err=", tostring(err))

            local peers = upstream.get_backup_peers("foo")
            for _, p in ipairs(peers) do
                ngx.say(p.name)
            end
        }
    }
--- request
GET /t
--- response_body
add_server=true err=nil
add_peer=true err=nil
127.0.0.1:12355
127.0.0.1:12399
--- no_error_log
[error]



=== TEST 22: set_peer_max_fails 允许 0 且拒绝负数
--- http_config
    upstream foo {
        server 127.0.0.1:12354;
        server 127.0.0.1:12355;
    }
--- config
    location = /t {
        content_by_lua_block {
            local upstream = require "ngx.dynamic_upstream"
            local ret, err = upstream.set_peer_max_fails("foo", false, 0, 0)
            ngx.say("zero=", tostring(ret), " err=", tostring(err))

            ret, err = upstream.set_peer_max_fails("foo", false, 0, -1)
            ngx.say("negative=", tostring(ret), " err=", err)
        }
    }
--- request
GET /t
--- response_body
zero=0 err=nil
negative=nil err=must be greater than or equal to 0
--- no_error_log
[error]



=== TEST 22b: set_peer_max_conns 允许 0 且拒绝负数
--- http_config
    upstream foo {
        server 127.0.0.1:12354;
        server 127.0.0.1:12355;
    }
--- config
    location = /t {
        content_by_lua_block {
            local upstream = require "ngx.dynamic_upstream"
            local ret, err = upstream.set_peer_max_conns("foo", false, 0, 0)
            ngx.say("zero=", tostring(ret), " err=", tostring(err))

            ret, err = upstream.set_peer_max_conns("foo", false, 0, -1)
            ngx.say("negative=", tostring(ret), " err=", err)
        }
    }
--- request
GET /t
--- response_body
zero=0 err=nil
negative=nil err=must be greater than or equal to 0
--- no_error_log
[error]



=== TEST 23: add_server 允许 max_fails=0 且拒绝非法参数
--- http_config
    upstream foo {
        server 127.0.0.1:12354;
    }
--- config
    location = /t {
        content_by_lua_block {
            local upstream = require "ngx.dynamic_upstream"

            local ok, err = upstream.add_server("foo", "127.0.0.1:12399", 0, 1, 10, false)
            ngx.say("weight=", tostring(ok), " err=", err)

            ok, err = upstream.add_server("foo", "127.0.0.1:12400", 1, 0, 10, false)
            ngx.say("max_fails_zero=", tostring(ok), " err=", tostring(err))

            ok, err = upstream.add_server("foo", "127.0.0.1:12402", 1, -1, 10, false)
            ngx.say("max_fails_negative=", tostring(ok), " err=", err)

            ok, err = upstream.add_server("foo", "127.0.0.1:12401", 1, 1, 0, false)
            ngx.say("fail_timeout=", tostring(ok), " err=", err)
        }
    }
--- request
GET /t
--- response_body
weight=nil err=weight must be greater than 0
max_fails_zero=true err=nil
max_fails_negative=nil err=max_fails must be greater than or equal to 0
fail_timeout=nil err=fail_timeout must be greater than 0
--- no_error_log
[error]



=== TEST 24: add_server + add_peer 可创建首个 backup 链
--- http_config
    upstream foo {
        server 127.0.0.1:12354;
    }
--- config
    location = /t {
        content_by_lua_block {
            local upstream = require "ngx.dynamic_upstream"
            local ok, err = upstream.add_server("foo", "127.0.0.1:12399", 2, 3, 20, true)
            ngx.say("add_server=", tostring(ok), " err=", tostring(err))

            ok, err = upstream.add_peer("foo", "127.0.0.1:12399")
            ngx.say("add_peer=", tostring(ok), " err=", tostring(err))

            local peers = upstream.get_backup_peers("foo")
            for _, p in ipairs(peers) do
                ngx.say(string.format("id=%d name=%s weight=%d max_fails=%d fail_timeout=%d",
                    p.id, p.name, p.weight, p.max_fails, p.fail_timeout))
            end
        }
    }
--- request
GET /t
--- response_body
add_server=true err=nil
add_peer=true err=nil
id=0 name=127.0.0.1:12399 weight=2 max_fails=3 fail_timeout=20
--- no_error_log
[error]



=== TEST 25: zone upstream 拒绝所有写接口
--- http_config
    upstream foo {
        zone foo 1m;
        server 127.0.0.1:12354;
        server 127.0.0.1:12355;
    }
--- config
    location = /t {
        content_by_lua_block {
            local upstream = require "ngx.dynamic_upstream"

            local function report(name, ok, err)
                ngx.say(name, "=", tostring(ok), " err=", tostring(err))
            end

            report("set_peer_down", upstream.set_peer_down("foo", false, 0, true))
            report("set_peer_weight", upstream.set_peer_weight("foo", false, 0, 2))
            report("set_peer_max_fails", upstream.set_peer_max_fails("foo", false, 0, 2))
            report("set_peer_max_conns", upstream.set_peer_max_conns("foo", false, 0, 10))
            report("set_peer_fail_timeout", upstream.set_peer_fail_timeout("foo", false, 0, 20))

            report("add_server", upstream.add_server("foo", "127.0.0.1:12399", 1, 1, 10, false))

            report("add_peer", upstream.add_peer("foo", "127.0.0.1:12355"))
            report("remove_peer", upstream.remove_peer("foo", "127.0.0.1:12354"))
            report("remove_server", upstream.remove_server("foo", "127.0.0.1:12355"))
        }
    }
--- request
GET /t
--- response_body
set_peer_down=nil err=upstream zone is not supported
set_peer_weight=nil err=upstream zone is not supported
set_peer_max_fails=nil err=upstream zone is not supported
set_peer_max_conns=nil err=upstream zone is not supported
set_peer_fail_timeout=nil err=upstream zone is not supported
add_server=nil err=upstream zone is not supported
add_peer=nil err=upstream zone is not supported
remove_peer=nil err=upstream zone is not supported
remove_server=nil err=upstream zone is not supported
--- no_error_log
[error]



=== TEST 26: add_server 可选 max_conns 参数传递到 peer
--- http_config
    upstream foo {
        server 127.0.0.1:12354;
    }
--- config
    location = /t {
        content_by_lua_block {
            local upstream = require "ngx.dynamic_upstream"

            -- 1. add_server 传 7 参 (最后一位 max_conns=100)
            local ok, err = upstream.add_server("foo", "127.0.0.1:12355",
                                                1, 1, 10, false, 100)
            ngx.say("add_server=", tostring(ok), " err=", tostring(err))

            -- 2. get_servers 应读到 max_conns=100
            for _, s in ipairs(upstream.get_servers("foo")) do
                if s.addr == "127.0.0.1:12355" then
                    ngx.say("server.max_conns=", s.max_conns or 0)
                end
            end

            -- 3. add_peer 后 peer 层也应继承 max_conns=100
            local ok2, err2 = upstream.add_peer("foo", "127.0.0.1:12355")
            ngx.say("add_peer=", tostring(ok2), " err=", tostring(err2))
            local peers = upstream.get_primary_peers("foo")
            for _, p in ipairs(peers) do
                if p.name == "127.0.0.1:12355" then
                    ngx.say("peer.max_conns=", p.max_conns)
                end
            end

            -- 4. 向后兼容: 不传 max_conns (6 参) 仍然合法, 默认 0
            local ok3 = upstream.add_server("foo", "127.0.0.1:12356",
                                            1, 1, 10, false)
            ngx.say("add_server_6arg=", tostring(ok3))
            for _, s in ipairs(upstream.get_servers("foo")) do
                if s.addr == "127.0.0.1:12356" then
                    ngx.say("server_6arg.max_conns=", s.max_conns or 0)
                end
            end

            -- 5. max_conns 负数拒绝
            local ok4, err4 = upstream.add_server("foo", "127.0.0.1:12357",
                                                  1, 1, 10, false, -1)
            ngx.say("neg=", tostring(ok4), " err=", err4)
        }
    }
--- request
GET /t
--- response_body
add_server=true err=nil
server.max_conns=100
add_peer=true err=nil
peer.max_conns=100
add_server_6arg=true
server_6arg.max_conns=0
neg=nil err=max_conns must be greater than or equal to 0
--- no_error_log
[error]



=== TEST 27: remove_peer 支持 3 参 (is_backup, peer_id) 形式
--- http_config
    upstream foo {
        server 127.0.0.1:12354;
        server 127.0.0.1:12355;
        server 127.0.0.1:12356;
        server 127.0.0.1:12357 backup;
        server 127.0.0.1:12358 backup;
    }
--- config
    location = /t {
        content_by_lua_block {
            local upstream = require "ngx.dynamic_upstream"

            -- 1. 3 参按 id 删 primary[1] (留 :12354 和 :12356)
            local ok, err = upstream.remove_peer("foo", false, 1)
            ngx.say("prim_by_id=", tostring(ok), " err=", tostring(err))
            local p = upstream.get_primary_peers("foo")
            ngx.say("prim_names=",
                    p[1].name, ",", p[2].name)

            -- 2. 3 参按 id 删 backup[0] (留 :12358)
            ok, err = upstream.remove_peer("foo", true, 0)
            ngx.say("bkp_by_id=", tostring(ok), " err=", tostring(err))
            local b = upstream.get_backup_peers("foo")
            ngx.say("bkp_count=", #b, " bkp_name=", b[1].name)

            -- 3. 非法 peer_id 拒绝
            ok, err = upstream.remove_peer("foo", false, 99)
            ngx.say("bad_id=", tostring(ok), " err=", err)

            -- 4. 2 参老接口仍然工作 (按地址删)
            ok, err = upstream.remove_peer("foo", "127.0.0.1:12356")
            ngx.say("legacy_addr=", tostring(ok), " err=", tostring(err))
            p = upstream.get_primary_peers("foo")
            ngx.say("remaining_prim=", #p, " name=", p[1].name)

            -- 5. 参数个数错误 (4 参) 拒绝
            ok, err = pcall(upstream.remove_peer, "foo", false, 0, "extra")
            ngx.say("arity_err=", tostring(ok))
        }
    }
--- request
GET /t
--- response_body
prim_by_id=true err=nil
prim_names=127.0.0.1:12354,127.0.0.1:12356
bkp_by_id=true err=nil
bkp_count=1 bkp_name=127.0.0.1:12358
bad_id=nil err=bad peer id
legacy_addr=true err=nil
remaining_prim=1 name=127.0.0.1:12354
arity_err=false
--- no_error_log
[error]



=== TEST 28: remove_peer 重名 peer 场景: by-name 只删第一个匹配
--- http_config
    upstream foo {
        server 127.0.0.1:12354;
        server 127.0.0.1:12354;
        server 127.0.0.1:12354;
        server 127.0.0.1:12399;
    }
--- config
    location = /t {
        content_by_lua_block {
            local upstream = require "ngx.dynamic_upstream"

            -- 重名 peer 场景: 4 个 peer (3 个同地址 + 1 个不同)
            local peers = upstream.get_primary_peers("foo")
            ngx.say("before=", #peers)

            -- by-name 删 "127.0.0.1:12354" — 应该只删 1 个, 不是 3 个全删
            local ok, err = upstream.remove_peer("foo", "127.0.0.1:12354")
            ngx.say("rm=", tostring(ok), " err=", tostring(err))

            peers = upstream.get_primary_peers("foo")
            ngx.say("after=", #peers)

            -- 数一下剩余 peer 的 name 分布
            local count_dup = 0
            local count_other = 0
            for _, p in ipairs(peers) do
                if p.name == "127.0.0.1:12354" then count_dup = count_dup + 1 end
                if p.name == "127.0.0.1:12399" then count_other = count_other + 1 end
            end
            ngx.say("dup_remaining=", count_dup, " other_remaining=", count_other)
        }
    }
--- request
GET /t
--- response_body
before=4
rm=true err=nil
after=3
dup_remaining=2 other_remaining=1
--- no_error_log
[error]



=== TEST 29: remove_peer 重名 peer 场景: by-id 精确删指定那一个
--- http_config
    upstream foo {
        server 127.0.0.1:12354;
        server 127.0.0.1:12354;
        server 127.0.0.1:12354;
    }
--- config
    location = /t {
        content_by_lua_block {
            local upstream = require "ngx.dynamic_upstream"

            local peers = upstream.get_primary_peers("foo")
            ngx.say("before=", #peers)

            -- by-id 删 id=1 — 重名场景下也只删 id=1 这一个,
            -- id=0 和 id=2 两个同名 peer 必须保留
            local ok, err = upstream.remove_peer("foo", false, 1)
            ngx.say("rm=", tostring(ok), " err=", tostring(err))

            peers = upstream.get_primary_peers("foo")
            ngx.say("after=", #peers)

            -- peer->number 必须和实际链长度一致 (修复前 number 会撒谎)
            ngx.say("count_consistency=", (#peers == 2))

            -- 剩 2 个同名 peer 仍然在链上
            local same = 0
            for _, p in ipairs(peers) do
                if p.name == "127.0.0.1:12354" then same = same + 1 end
            end
            ngx.say("same_remaining=", same)
        }
    }
--- request
GET /t
--- response_body
before=3
rm=true err=nil
after=2
count_consistency=true
same_remaining=2
--- no_error_log
[error]
