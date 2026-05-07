# vim:set ft= ts=4 sw=4 et fdm=marker:

BEGIN {
    if (!$^C && !$ENV{NGX_LUA_UPSTREAM_WRK_ULIMIT_SET}) {
        $ENV{NGX_LUA_UPSTREAM_WRK_ULIMIT_SET} = 1;
        $ENV{PERL5LIB} = join ":", @INC, ($ENV{PERL5LIB} // ());

        exec "/bin/zsh", "-c",
             "ulimit -SHn 102400 2>/dev/null || ulimit -SHn 65530 2>/dev/null || true; exec \"\$@\"",
             "ngx-lua-upstream-ulimit", $^X, $0, @ARGV;

        die "failed to re-exec test with raised ulimit: $!";
    }
}

use Test::Nginx::Socket::Lua;

repeat_each(1);
workers(4);
worker_connections(4096);

plan tests => repeat_each() * (blocks() * 3);

no_long_string();
no_shuffle();

run_tests();

__DATA__

=== TEST 1: wrk stays stable while worker(4) mutates upstream peers
--- http_config
    upstream wrk_up {
        server 127.0.0.1:$TEST_NGINX_RAND_PORT_1;
        server 127.0.0.1:$TEST_NGINX_RAND_PORT_2;
    }

    server {
        listen 127.0.0.1:$TEST_NGINX_RAND_PORT_1;
        location / {
            return 200 "a\n";
        }
    }

    server {
        listen 127.0.0.1:$TEST_NGINX_RAND_PORT_2;
        location / {
            return 200 "b\n";
        }
    }

    server {
        listen 127.0.0.1:$TEST_NGINX_RAND_PORT_3;
        location / {
            return 200 "c\n";
        }
    }
--- config
    location = /proxy {
        proxy_pass http://wrk_up;
    }

    location = /t {
        content_by_lua_block {
            local upstream = require "ngx.dynamic_upstream"

            local wrk = "/usr/local/bin/wrk"
            local server_port = os.getenv("TEST_NGINX_SERVER_PORT") or "1984"
            local backend = "127.0.0.1:$TEST_NGINX_RAND_PORT_3"
            local out = "/tmp/ngx_lua_upstream_wrk_" .. ngx.worker.pid() .. ".out"
            local pidfile = out .. ".pid"

            os.remove(out)
            os.remove(pidfile)

            local cmd = string.format(
                "/bin/zsh -lc 'ulimit -SHn 102400 2>/dev/null || ulimit -SHn 65530 2>/dev/null || true; exec %s -t4 -c64 -d5s --timeout 2s http://127.0.0.1:%s/proxy' > %s 2>&1 & echo $! > %s",
                wrk, server_port, out, pidfile)

            local ok = os.execute(cmd)
            if ok ~= true and ok ~= 0 then
                ngx.say("spawn_wrk=false")
                return
            end

            ngx.sleep(0.2)

            for i = 1, 60 do
                local weight = (i % 7) + 1
                local id = i % 2

                assert(upstream.set_peer_weight("wrk_up", false, id, weight))
                assert(upstream.set_peer_max_fails("wrk_up", false, id, (i % 5) + 1))
                assert(upstream.set_peer_fail_timeout("wrk_up", false, id, (i % 20) + 1))

                local added, err = upstream.add_server("wrk_up", backend, 1, 1, 10, false)
                assert(added, err)
                added, err = upstream.add_peer("wrk_up", backend)
                assert(added, err)

                ngx.sleep(0.02)

                local removed
                removed, err = upstream.remove_peer("wrk_up", backend)
                assert(removed, err)
                removed, err = upstream.remove_server("wrk_up", backend)
                assert(removed, err)

                ngx.sleep(0.02)
            end

            local pf = assert(io.open(pidfile, "r"))
            local pid = pf:read("*l")
            pf:close()

            for _ = 1, 30 do
                local alive = os.execute("kill -0 " .. pid .. " >/dev/null 2>&1")
                if alive ~= true and alive ~= 0 then
                    break
                end
                ngx.sleep(0.2)
            end

            local f = assert(io.open(out, "r"))
            local body = f:read("*a")
            f:close()

            local requests = tonumber(body:match("(%d+)%s+requests in")) or 0
            local non2xx = tonumber(body:match("Non%-2xx or 3xx responses:%s+(%d+)")) or 0
            local c, r, w, t = body:match("Socket errors:%s+connect%s+(%d+),%s+read%s+(%d+),%s+write%s+(%d+),%s+timeout%s+(%d+)")
            local socket_errors = (tonumber(c) or 0) + (tonumber(r) or 0)
                                  + (tonumber(w) or 0) + (tonumber(t) or 0)

            ngx.say("spawn_wrk=true")
            ngx.say("requests_gt_100=", tostring(requests > 100))
            ngx.say("non2xx=", non2xx)
            ngx.say("socket_errors=", socket_errors)
            ngx.say("final_peer_count=", #upstream.get_primary_peers("wrk_up"))
        }
    }
--- request
GET /t
--- timeout: 15
--- response_body
spawn_wrk=true
requests_gt_100=true
non2xx=0
socket_errors=0
final_peer_count=2
--- no_error_log
[error]



=== TEST 2: wrk stays stable while slow in-flight requests overlap add/remove churn
--- http_config
    upstream wrk_release {
        server 127.0.0.1:$TEST_NGINX_RAND_PORT_1;
        server 127.0.0.1:$TEST_NGINX_RAND_PORT_2;
    }

    server {
        listen 127.0.0.1:$TEST_NGINX_RAND_PORT_1;
        location / {
            content_by_lua_block {
                ngx.sleep(0.08)
                ngx.say("slow-a")
            }
        }
    }

    server {
        listen 127.0.0.1:$TEST_NGINX_RAND_PORT_2;
        location / {
            content_by_lua_block {
                ngx.sleep(0.08)
                ngx.say("slow-b")
            }
        }
    }

    server {
        listen 127.0.0.1:$TEST_NGINX_RAND_PORT_3;
        location / {
            content_by_lua_block {
                ngx.sleep(0.08)
                ngx.say("slow-c")
            }
        }
    }
--- config
    location = /proxy {
        proxy_pass http://wrk_release;
    }

    location = /t {
        content_by_lua_block {
            local upstream = require "ngx.dynamic_upstream"

            local wrk = "/usr/local/bin/wrk"
            local server_port = os.getenv("TEST_NGINX_SERVER_PORT") or "1984"
            local backend = "127.0.0.1:$TEST_NGINX_RAND_PORT_3"
            local out = "/tmp/ngx_lua_upstream_release_" .. ngx.worker.pid() .. ".out"
            local pidfile = out .. ".pid"

            os.remove(out)
            os.remove(pidfile)

            local cmd = string.format(
                "/bin/zsh -lc 'ulimit -SHn 102400 2>/dev/null || ulimit -SHn 65530 2>/dev/null || true; exec %s -t4 -c48 -d5s --timeout 3s http://127.0.0.1:%s/proxy' > %s 2>&1 & echo $! > %s",
                wrk, server_port, out, pidfile)

            local ok = os.execute(cmd)
            if ok ~= true and ok ~= 0 then
                ngx.say("spawn_wrk=false")
                return
            end

            ngx.sleep(0.2)

            for i = 1, 80 do
                local id = i % 2
                local weight = (i % 9) + 1
                local added, err = upstream.add_server("wrk_release", backend, 1, 1, 10, false)
                assert(added, err)

                added, err = upstream.add_peer("wrk_release", backend)
                assert(added, err)

                assert(upstream.set_peer_weight("wrk_release", false, id, weight))
                assert(upstream.set_peer_max_fails("wrk_release", false, id, (i % 4) + 1))
                assert(upstream.set_peer_fail_timeout("wrk_release", false, id, (i % 15) + 1))

                ngx.sleep(0.015)

                local removed
                removed, err = upstream.remove_peer("wrk_release", backend)
                assert(removed, err)
                removed, err = upstream.remove_server("wrk_release", backend)
                assert(removed, err)

                ngx.sleep(0.015)
            end

            local pf = assert(io.open(pidfile, "r"))
            local pid = pf:read("*l")
            pf:close()

            for _ = 1, 30 do
                local alive = os.execute("kill -0 " .. pid .. " >/dev/null 2>&1")
                if alive ~= true and alive ~= 0 then
                    break
                end
                ngx.sleep(0.2)
            end

            local f = assert(io.open(out, "r"))
            local body = f:read("*a")
            f:close()

            local requests = tonumber(body:match("(%d+)%s+requests in")) or 0
            local non2xx = tonumber(body:match("Non%-2xx or 3xx responses:%s+(%d+)")) or 0
            local c, r, w, t = body:match("Socket errors:%s+connect%s+(%d+),%s+read%s+(%d+),%s+write%s+(%d+),%s+timeout%s+(%d+)")
            local socket_errors = (tonumber(c) or 0) + (tonumber(r) or 0)
                                  + (tonumber(w) or 0) + (tonumber(t) or 0)

            ngx.say("spawn_wrk=true")
            ngx.say("requests_gt_50=", tostring(requests > 50))
            ngx.say("non2xx=", non2xx)
            ngx.say("socket_errors=", socket_errors)
            ngx.say("final_peer_count=", #upstream.get_primary_peers("wrk_release"))
        }
    }
--- request
GET /t
--- timeout: 15
--- response_body
spawn_wrk=true
requests_gt_50=true
non2xx=0
socket_errors=0
final_peer_count=2
--- no_error_log
[error]
