# vim:set ft= ts=4 sw=4 et fdm=marker:

use Test::Nginx::Socket::Lua;

repeat_each(1);
workers(1);

plan tests => repeat_each() * (blocks() * 3);

no_long_string();
no_shuffle();

$ENV{TEST_NGINX_MEMORY_CHURN_COUNT} ||= 1000;

run_tests();

__DATA__

=== TEST 1: worker RSS after adding and removing dynamic servers/peers
--- http_config
    upstream mem_churn {
        server 127.0.0.1:20601;
    }
--- config
    location = /t {
        content_by_lua_block {
            local upstream = require "ngx.dynamic_upstream"
            local pid = ngx.worker.pid()
            local n = $TEST_NGINX_MEMORY_CHURN_COUNT

            local function rss_kb()
                local f = assert(io.popen("ps -o rss= -p " .. pid))
                local out = f:read("*a") or ""
                f:close()
                return assert(tonumber(out:match("%d+")), out)
            end

            local function addr(i)
                local base = i - 1
                local second = 88 + math.floor(base / (250 * 250))
                local rem = base % (250 * 250)
                local third = math.floor(rem / 250)
                local fourth = rem % 250 + 1

                assert(second < 255, "TEST_NGINX_MEMORY_CHURN_COUNT is too large")
                return string.format("127.%d.%d.%d:30000",
                                     second, third, fourth)
            end

            local function count()
                local peers = assert(upstream.get_primary_peers("mem_churn"))
                local servers = assert(upstream.get_servers("mem_churn"))
                return #servers, #peers
            end

            local initial_servers, initial_peers = count()
            local rss_before = rss_kb()

            for i = 1, n do
                local address = addr(i)
                assert(upstream.add_server("mem_churn", address, 1, 1, 10, false))
                assert(upstream.add_peer("mem_churn", address))
            end

            local servers_after_add, peers_after_add = count()
            local rss_after_add = rss_kb()

            for i = 1, n do
                local address = addr(i)
                assert(upstream.remove_peer("mem_churn", address))
                assert(upstream.remove_server("mem_churn", address))
            end

            local servers_final, peers_final = count()
            collectgarbage("collect")
            ngx.sleep(0.2)
            local rss_after_remove = rss_kb()

            ngx.say("pid=", pid)
            ngx.say("churn_count=", n)
            ngx.say("initial_servers=", initial_servers,
                    " initial_peers=", initial_peers)
            ngx.say("servers_after_add=", servers_after_add,
                    " peers_after_add=", peers_after_add)
            ngx.say("servers_final=", servers_final,
                    " peers_final=", peers_final)
            ngx.say("rss_before_kb=", rss_before)
            ngx.say("rss_after_add_kb=", rss_after_add)
            ngx.say("rss_after_remove_kb=", rss_after_remove)
            ngx.say("rss_add_delta_kb=", rss_after_add - rss_before)
            ngx.say("rss_remove_delta_kb=", rss_after_remove - rss_after_add)
            ngx.say("rss_after_remove_lt_after_add=",
                    tostring(rss_after_remove < rss_after_add))
            ngx.say("count_ok=",
                    tostring(servers_after_add == initial_servers + n
                             and peers_after_add == initial_peers + n
                             and servers_final == initial_servers
                             and peers_final == initial_peers))
        }
    }
--- request
GET /t
--- response_body_like eval
qr/^pid=\d+\nchurn_count=\d+\ninitial_servers=1 initial_peers=1\nservers_after_add=\d+ peers_after_add=\d+\nservers_final=1 peers_final=1\nrss_before_kb=\d+\nrss_after_add_kb=\d+\nrss_after_remove_kb=\d+\nrss_add_delta_kb=-?\d+\nrss_remove_delta_kb=-?\d+\nrss_after_remove_lt_after_add=(?:true|false)\ncount_ok=true\n$/
--- no_error_log
[error]
