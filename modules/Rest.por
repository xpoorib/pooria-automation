# Rest: HTTP APIs with headers, JSON and careful retries. Permission:
# network=<host>. Each redirect is checked against the policy too.
use Auto.
use Collections.
use Conversion.
use JSON.
use Strings.
use Time.

native http_request(method as Text, url as Text, headers as Map[Any, Any], body as Text, timeout_ms as Int) as Map[Any, Any].

# Percent-encode text for use in a URL.
function url_encode(text as Text) as Text
  let out as List[Any] be [].
  for b in str_bytes(text) do
    let c be Conversion.expect_int(b).
    if c >= 48 and c <= 57 or c >= 65 and c <= 90 or c >= 97 and c <= 122 or c == 45 or c == 46 or c == 95 or c == 126 then
      Collections.push(out, Strings.chr(c)).
    else
      let digits be "0123456789ABCDEF".
      Collections.push(out, "%" + Strings.slice(digits, c / 16, c / 16 + 1) + Strings.slice(digits, c % 16, c % 16 + 1)).
    end
  end
  return Strings.join(out, "").
end

native bin_str_bytes(text as Text) as List[Any].

function str_bytes(text as Text) as List[Any]
  return bin_str_bytes(text).
end

# Add query parameters to a URL.
function with_query(url as Text, query as Map[Any, Any]) as Text
  let parts as List[Any] be [].
  for k in Collections.sort(Collections.keys(query)) do
    Collections.push(parts, url_encode(to_text(k)) + "=" + url_encode(to_text(query[k]))).
  end
  if len(parts) == 0 then
    return url.
  end
  if Strings.contains(url, "?") then
    return url + "&" + Strings.join(parts, "&").
  end
  return url + "?" + Strings.join(parts, "&").
end

# One request. Options:
#   headers (Map), query (Map), json (any value) or body (Text),
#   timeout_ms (30000), retries (2), delay_ms (500), check (false)
# Connection errors, 429 and 502-504 are retried for GET, HEAD, PUT and
# DELETE only, since repeating a POST could act twice. Retry-After is
# honored up to 60 seconds. `check` raises on a status of 400 or more.
# Returns ok, status, headers, body, json (nil when the body is not JSON),
# simulated.
function request(method as Text, url as Text, options as Map[Any, Any]) as Map[Any, Any]
  Auto.known(options, ["headers", "query", "json", "body", "timeout_ms", "retries", "delay_ms", "check"], "Rest.request").
  let verb be Strings.upper(method).
  let headers as Map[Any, Any] be {}.
  let given be Auto.opt_map(options, "headers").
  for k in given do
    set headers[k] to given[k].
  end
  let body be Auto.opt_text(options, "body", "").
  if Collections.has(options, "json") then
    set body to JSON.stringify(options["json"]).
    set headers["Content-Type"] to "application/json".
  end
  let target be with_query(url, Auto.opt_map(options, "query")).
  let tries be 1.
  if Collections.contains(["GET", "HEAD", "PUT", "DELETE"], verb) then
    set tries to Auto.opt_int(options, "retries", 2) + 1.
  end
  let pause be Auto.opt_int(options, "delay_ms", 500).
  let response as Map[Any, Any] be {}.
  for i from 1 to tries do
    let failed be false.
    attempt
      set response to http_request(verb, target, headers, body, Auto.opt_int(options, "timeout_ms", 30000)).
    rescue e as Error
      if e.kind != "http" or i == tries then
        raise e.
      end
      set failed to true.
    end
    let wait be pause.
    if not failed then
      let status be Conversion.expect_int(response["status"]).
      if not Collections.contains([429, 502, 503, 504], status) or i == tries then
        break.
      end
      let h be Conversion.expect_map(response["headers"]).
      if Collections.has(h, "retry-after") then
        attempt
          set wait to to_int(to_text(h["retry-after"])) * 1000.
        rescue e as Error
          set wait to pause.
        end
        if wait > 60000 or wait < 0 then
          break.
        end
      end
    end
    Auto.call("history", { "event": "retry", "fields": { "attempt": i, "kind": "http" } }).
    Time.sleep(wait).
    set pause to pause * 2.
  end
  let status be Conversion.expect_int(response["status"]).
  let text be Conversion.expect_text(response["body"]).
  let out as Map[Any, Any] be { "ok": status >= 200 and status < 300, "status": status, "headers": response["headers"], "body": text, "json": nil, "simulated": status == 0 }.
  if status == 0 then
    set out["ok"] to true.
  else if JSON.valid(text) then
    set out["json"] to JSON.parse(text).
  end
  if Auto.opt_bool(options, "check", false) and status >= 400 then
    Auto.fail("http", verb + " " + url + " returned status " + to_text(status)).
  end
  return out.
end

# GET with default options.
function get(url as Text) as Map[Any, Any]
  return request("GET", url, {}).
end

# POST a value as JSON.
function post_json(url as Text, value as Any) as Map[Any, Any]
  return request("POST", url, { "json": value }).
end
