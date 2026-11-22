/*
  Parsing.cpp - HTTP request parsing.

  Copyright (c) 2015 Ivan Grokhotkov. All rights reserved.

  This library is free software; you can redistribute it and/or
  modify it under the terms of the GNU Lesser General Public
  License as published by the Free Software Foundation; either
  version 2.1 of the License, or (at your option) any later version.

  This library is distributed in the hope that it will be useful,
  but WITHOUT ANY WARRANTY; without even the implied warranty of
  MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the GNU
  Lesser General Public License for more details.

  You should have received a copy of the GNU Lesser General Public
  License along with this library; if not, write to the Free Software
  Foundation, Inc., 51 Franklin St, Fifth Floor, Boston, MA  02110-1301  USA
  Modified 8 May 2015 by Hristo Gochkov (proper post and file upload handling)
*/

#include <Arduino.h>
#include <esp32-hal-log.h>
#include "WiFiServer.h"
#include "WiFiClient.h"
#include "WebServer.h"
#include <new>
#include "detail/mimetable.h"

#ifndef WEBSERVER_MAX_POST_ARGS
#define WEBSERVER_MAX_POST_ARGS 32
#endif

#define __STR(a) #a
#define _STR(a) __STR(a)
const char * _http_method_str[] = {
#define XX(num, name, string) _STR(name),
  HTTP_METHOD_MAP(XX)
#undef XX
};

static const char Content_Type[] PROGMEM = "Content-Type";

// brain_zero: everything below runs before any password check, so every read has a size and time
// limit. Replaces the 2.0.17 parser: CVE-2026-42854 (boundary-sized stack array), unbounded lines,
// bodies and argument counts, endless waits on a stalled form, and the raw-body path that left
// upload() null. See ../PATCHES.md.
namespace {
constexpr size_t MAX_LINE = 2048, MAX_HEADERS = 48, MAX_HEAD = 8192, MAX_BODY = 8192, MAX_ARGS = 128;
constexpr size_t MAX_BOUNDARY = 70;  // RFC 2046
constexpr size_t MAX_PARTS = 8, MAX_FIELD = 1024;
constexpr size_t MAX_UPLOAD = 4u * 1024 * 1024;
constexpr uint32_t HEAD_MS = 5000, BODY_MS = 5000, IDLE_MS = 5000, UPLOAD_MS = 180000;

// One byte before both deadlines, or -1.
int readByte(WiFiClient &client, uint32_t started, uint32_t total_ms, uint32_t idle_ms) {
  const uint32_t waiting = millis();
  for (;;) {
    const uint32_t now = millis();
    if (now - started >= total_ms || now - waiting >= idle_ms) return -1;
    const int b = client.read();
    if (b >= 0) return b;
    if (!client.connected() && !client.available()) return -1;
    delay(1);
  }
}

// One header line without its line ending.
bool readLine(WiFiClient &client, String &out, uint32_t started) {
  out = "";
  for (;;) {
    const int b = readByte(client, started, HEAD_MS, IDLE_MS);
    if (b <= 0) return false;
    if (b == '\n') return true;
    if (b == '\r') continue;
    if (out.length() >= MAX_LINE) return false;
    out += char(b);
  }
}

size_t separators(const String &query) {
  size_t n = 0;
  for (size_t i = 0; i < query.length(); ++i) n += query.charAt(i) == '&';
  return n;
}

bool decimal(const String &text, size_t &out) {
  if (!text.length() || text.length() > 9) return false;
  out = 0;
  for (size_t i = 0; i < text.length(); ++i) {
    if (text.charAt(i) < '0' || text.charAt(i) > '9') return false;
    out = out * 10 + size_t(text.charAt(i) - '0');
  }
  return true;
}

// The value of `key` (given as `name="`) in a Content-Disposition line.
bool quoted(const String &line, const char *key, String &out) {
  const int at = line.indexOf(key);
  if (at < 0) return false;
  const int from = at + int(strlen(key)), to = line.indexOf('"', from);
  if (to < 0) return false;
  out = line.substring(from, to);
  return true;
}

// A multipart body: never reads past Content-Length.
struct Body {
  WiFiClient &client;
  size_t left;
  uint32_t started;

  int read() {
    if (!left) return -1;
    const int b = readByte(client, started, UPLOAD_MS, IDLE_MS);
    if (b >= 0) --left;
    return b;
  }
  bool line(String &out) {
    out = "";
    for (;;) {
      const int b = read();
      if (b <= 0) return false;
      if (b == '\n') return true;
      if (b == '\r') continue;
      if (out.length() >= MAX_LINE) return false;
      out += char(b);
    }
  }
};
}  // namespace

bool WebServer::_parseRequest(WiFiClient& client) {
  const uint32_t started = millis();
  for (int i = 0; i < _headerKeysCount; ++i) _currentHeaders[i].value = String();
  _hostHeader = String();
  _currentHandler = nullptr;
  _currentUpload.reset();
  _currentRaw.reset();
  _chunked = false;
  _clientContentLength = 0;

  String line;
  if (!readLine(client, line, started)) return false;
  const int target = line.indexOf(' '), version = target < 0 ? -1 : line.indexOf(' ', target + 1);
  if (target <= 0 || version <= target + 1) return false;
  const String protocol = line.substring(version + 1);
  if (protocol != "HTTP/1.1" && protocol != "HTTP/1.0") return false;
  _currentVersion = protocol == "HTTP/1.1" ? 1 : 0;

  const String name = line.substring(0, target);
  HTTPMethod method = HTTP_ANY;
  for (size_t i = 0; i < sizeof(_http_method_str) / sizeof(const char *); ++i) {
    if (name == _http_method_str[i]) { method = HTTPMethod(i); break; }
  }
  if (method == HTTP_ANY) return false;

  String url = line.substring(target + 1, version), query;
  const int question = url.indexOf('?');
  if (question >= 0) {
    query = url.substring(question + 1);
    url = url.substring(0, question);
  }
  _currentMethod = method;
  _currentUri = url;
  for (RequestHandler *h = _firstHandler; h; h = h->next()) {
    if (h->canHandle(_currentMethod, _currentUri)) { _currentHandler = h; break; }
  }

  size_t length = 0, count = 0, head = 0;
  bool has_length = false, has_host = false;
  String type;
  for (;;) {
    if (!readLine(client, line, started)) return false;
    if (!line.length()) break;
    head += line.length();
    if (++count > MAX_HEADERS || head > MAX_HEAD) return false;
    const int colon = line.indexOf(':');
    if (colon <= 0) return false;
    const String key = line.substring(0, colon);
    String value = line.substring(colon + 1);
    value.trim();
    if (key.equalsIgnoreCase("Transfer-Encoding")) return false;
    if (key.equalsIgnoreCase("Content-Length")) {
      if (has_length || !decimal(value, length)) return false;
      has_length = true;
    } else if (key.equalsIgnoreCase("Host")) {
      if (has_host) return false;
      has_host = true;
      _hostHeader = value;
    } else if (key.equalsIgnoreCase(FPSTR(Content_Type))) {
      type = value;
    }
    _collectHeader(key.c_str(), value.c_str());
  }

  if (separators(query) >= MAX_ARGS) return false;
  if (method != HTTP_POST && method != HTTP_PUT && method != HTTP_PATCH && method != HTTP_DELETE) {
    if (length > MAX_BODY) return false;
    _parseArguments(query);
    client.flush();
    return true;
  }
  if (length > MAX_UPLOAD) return false;
  _clientContentLength = int(length);

  String media = type;
  media.toLowerCase();
  if (media.startsWith("multipart/")) {
    // Only upload routes take multipart bodies, and only from someone allowed to upload.
    if (method != HTTP_POST || !media.startsWith("multipart/form-data") ||
        !_currentHandler || !_currentHandler->canUpload(_currentUri)) return false;
    const int at = media.indexOf("boundary=");
    if (at < 0) return false;
    String boundary = type.substring(at + 9);
    const int end = boundary.indexOf(';');
    if (end >= 0) boundary = boundary.substring(0, end);
    boundary.trim();
    boundary.replace("\"", "");
    if (!boundary.length() || boundary.length() > MAX_BOUNDARY) return false;
    _parseArguments(query);
    if (_uploadAllowed && !_uploadAllowed()) return true;  // the route's own guard answers 401 or 403
    if (!_parseForm(client, boundary, length)) return false;
    client.flush();
    return true;
  }

  if (length > MAX_BODY) return false;
  std::unique_ptr<char[]> body(new (std::nothrow) char[length + 1]);
  if (!body) return false;
  const uint32_t body_started = millis();
  for (size_t i = 0; i < length; ++i) {
    const int b = readByte(client, body_started, BODY_MS, IDLE_MS);
    if (b < 0) return false;
    body[i] = char(b);
  }
  body[length] = '\0';

  const bool encoded = media.startsWith("application/x-www-form-urlencoded");
  if (encoded && length) {
    if (query.length()) query += '&';
    query += body.get();
    if (separators(query) >= MAX_ARGS) return false;
  }
  _parseArguments(query);
  if (!encoded && length) {
    RequestArgument& arg = _currentArgs[_currentArgCount++];  // _parseArguments leaves room for one
    arg.key = F("plain");
    arg.value = String(body.get());
  }
  client.flush();
  return true;
}

bool WebServer::_parseForm(WiFiClient& client, String boundary, uint32_t len) {
  Body body = {client, len, millis()};
  String line;
  if (!body.line(line) || line != String("--") + boundary) return false;

  char mark[4 + MAX_BOUNDARY + 1];
  const int mark_length = snprintf(mark, sizeof mark, "\r\n--%s", boundary.c_str());
  if (mark_length <= 4 || mark_length >= int(sizeof mark)) return false;

  RequestArgument fields[MAX_PARTS];
  size_t field_count = 0;
  for (size_t part = 0; part < MAX_PARTS; ++part) {
    String name, filename, type;
    bool named = false, file = false, headers_done = false;
    for (size_t h = 0; h < MAX_PARTS; ++h) {
      if (!body.line(line)) return false;
      if (!line.length()) { headers_done = true; break; }
      String lower = line;
      lower.toLowerCase();
      if (lower.startsWith("content-disposition:")) {
        named = quoted(line, " name=\"", name);
        file = quoted(line, " filename=\"", filename);
      } else if (lower.startsWith("content-type:")) {
        type = line.substring(13);
        type.trim();
      }
    }
    if (!headers_done || !named) return false;

    if (file) {
      _currentUpload.reset(new (std::nothrow) HTTPUpload());
      if (!_currentUpload) return false;
      _currentUpload->status = UPLOAD_FILE_START;
      _currentUpload->name = name;
      _currentUpload->filename = filename;
      _currentUpload->type = type;
      _currentUpload->totalSize = 0;
      _currentUpload->currentSize = 0;
      _currentHandler->upload(*this, _currentUri, *_currentUpload);
      _currentUpload->status = UPLOAD_FILE_WRITE;
    }

    String value;
    bool full = false;
    auto emit = [&](char c) {
      if (file) _uploadWriteByte(uint8_t(c));
      else if (c && value.length() < MAX_FIELD) value += c;
      else full = true;
    };
    for (int matched = 0; matched < mark_length;) {
      const int b = body.read();
      if (b < 0) return file ? _parseFormUploadAborted() : false;
      if (char(b) == mark[matched]) {
        ++matched;
        continue;
      }
      for (int i = 0; i < matched; ++i) emit(mark[i]);
      matched = char(b) == mark[0] ? 1 : 0;  // a boundary holds no CR
      if (!matched) emit(char(b));
      if (full) return false;
    }
    if (full) return false;

    if (file) {
      _currentHandler->upload(*this, _currentUri, *_currentUpload);
      _currentUpload->totalSize += _currentUpload->currentSize;
      _currentUpload->status = UPLOAD_FILE_END;
      _currentHandler->upload(*this, _currentUri, *_currentUpload);
    } else {
      fields[field_count].key = name;
      fields[field_count++].value = value;
    }

    // After a boundary: "--" ends the form, an empty line starts the next part.
    const int a = body.read(), b = body.read();
    if (a == '-' && b == '-') {
      if (!field_count) return true;
      std::unique_ptr<RequestArgument[]> all(new (std::nothrow) RequestArgument[_currentArgCount + field_count + 1]);
      if (!all) return false;
      for (int i = 0; i < _currentArgCount; ++i) all[i] = _currentArgs[i];
      for (size_t i = 0; i < field_count; ++i) all[_currentArgCount + i] = fields[i];
      delete[] _currentArgs;
      _currentArgs = all.release();
      _currentArgCount += field_count;
      return true;
    }
    if (a != '\r' || b != '\n') return false;
  }
  return false;
}

bool WebServer::_collectHeader(const char* headerName, const char* headerValue) {
  for (int i = 0; i < _headerKeysCount; i++) {
    if (_currentHeaders[i].key.equalsIgnoreCase(headerName)) {
            _currentHeaders[i].value=headerValue;
            return true;
        }
  }
  return false;
}

void WebServer::_parseArguments(String data) {
  log_v("args: %s", data.c_str());
  if (_currentArgs)
    delete[] _currentArgs;
  _currentArgs = 0;
  if (data.length() == 0) {
    _currentArgCount = 0;
    _currentArgs = new RequestArgument[1];
    return;
  }
  _currentArgCount = 1;

  for (int i = 0; i < (int)data.length(); ) {
    i = data.indexOf('&', i);
    if (i == -1)
      break;
    ++i;
    ++_currentArgCount;
  }
  log_v("args count: %d", _currentArgCount);

  _currentArgs = new RequestArgument[_currentArgCount+1];
  int pos = 0;
  int iarg;
  for (iarg = 0; iarg < _currentArgCount;) {
    int equal_sign_index = data.indexOf('=', pos);
    int next_arg_index = data.indexOf('&', pos);
    log_v("pos %d =@%d &@%d", pos, equal_sign_index, next_arg_index);
    if ((equal_sign_index == -1) || ((equal_sign_index > next_arg_index) && (next_arg_index != -1))) {
      log_e("arg missing value: %d", iarg);
      if (next_arg_index == -1)
        break;
      pos = next_arg_index + 1;
      continue;
    }
    RequestArgument& arg = _currentArgs[iarg];
    arg.key = urlDecode(data.substring(pos, equal_sign_index));
    arg.value = urlDecode(data.substring(equal_sign_index + 1, next_arg_index));
    log_v("arg %d key: %s value: %s", iarg, arg.key.c_str(), arg.value.c_str());
    ++iarg;
    if (next_arg_index == -1)
      break;
    pos = next_arg_index + 1;
  }
  _currentArgCount = iarg;
  log_v("args count: %d", _currentArgCount);

}

void WebServer::_uploadWriteByte(uint8_t b){
  if (_currentUpload->currentSize == HTTP_UPLOAD_BUFLEN){
    if(_currentHandler && _currentHandler->canUpload(_currentUri))
      _currentHandler->upload(*this, _currentUri, *_currentUpload);
    _currentUpload->totalSize += _currentUpload->currentSize;
    _currentUpload->currentSize = 0;
  }
  _currentUpload->buf[_currentUpload->currentSize++] = b;
}

String WebServer::urlDecode(const String& text)
{
	String decoded = "";
	char temp[] = "0x00";
	unsigned int len = text.length();
	unsigned int i = 0;
	while (i < len)
	{
		char decodedChar;
		char encodedChar = text.charAt(i++);
		if ((encodedChar == '%') && (i + 1 < len))
		{
			temp[2] = text.charAt(i++);
			temp[3] = text.charAt(i++);

			decodedChar = strtol(temp, NULL, 16);
		}
		else {
			if (encodedChar == '+')
			{
				decodedChar = ' ';
			}
			else {
				decodedChar = encodedChar;  // normal ascii char
			}
		}
		decoded += decodedChar;
	}
	return decoded;
}

bool WebServer::_parseFormUploadAborted(){
  _currentUpload->status = UPLOAD_FILE_ABORTED;
  if(_currentHandler && _currentHandler->canUpload(_currentUri))
    _currentHandler->upload(*this, _currentUri, *_currentUpload);
  return false;
}
