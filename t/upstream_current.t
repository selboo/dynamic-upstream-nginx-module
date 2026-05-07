# vim:set ft= ts=4 sw=4 et fdm=marker:
#   t/upstream_current.t
#   很小，专门测试一个 API：
#   - current_upstream_name() 在普通请求中返回 nil
#   - 在 balancer_by_lua / upstream balancer 阶段返回当前 upstream 名
#   这个和其他 3 个基本不重复。

use Test::Nginx::Socket::Lua;

repeat_each(1);

plan tests => repeat_each() * (blocks() * 3);

no_long_string();
no_shuffle();

run_tests();

__DATA__

=== TEST 1: current_upstream_name 在非 upstream 请求中返回 nil
--- http_config
    upstream foo {
        server 127.0.0.1:12354;
    }
--- config
    location = /t {
        proxy_pass http://foo;
    }
    location = /check {
        content_by_lua_block {
            local upstream = require "ngx.dynamic_upstream"
            -- 非代理请求下应返回 nil
            local name = upstream.current_upstream_name()
            ngx.say(tostring(name))
        }
    }
--- request
GET /check
--- response_body
nil
--- no_error_log
[error]



=== TEST 2: current_upstream_name 在 balancer_by_lua 中返回 upstream 名
--- http_config
    upstream bar {
        server 127.0.0.1:12354;
        balancer_by_lua_block {
            local upstream = require "ngx.dynamic_upstream"
            local name = upstream.current_upstream_name()
            ngx.log(ngx.WARN, "upstream_name=", tostring(name))
            local balancer = require "ngx.balancer"
            balancer.set_current_peer("127.0.0.1", 12354)
        }
    }
--- config
    location = /t {
        proxy_pass http://bar;
    }
--- request
GET /t
--- error_code: 502
--- response_body_like: 502 Bad Gateway
--- error_log
upstream_name=bar
