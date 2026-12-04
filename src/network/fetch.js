import { start, decode } from "hello:internal/http";

export const { Headers, fetch } = (() => {
  const token = /^[!#$%&'*+\-.^_`|~0-9a-z]+$/i;

  class Headers {
    #values = new Map();

    constructor(init = []) {
      const entries = init[Symbol.iterator] ? init : Object.entries(init);
      for (const entry of entries) {
        if (entry.length !== 2) throw new TypeError("Expected a header name and value");
        this.append(...entry);
      }
    }

    #name(name) {
      name = String(name).toLowerCase();
      if (!token.test(name)) throw new TypeError("Invalid header name");
      return name;
    }

    set(name, value) {
      name = this.#name(name);
      value = String(value).replace(/^[\t ]+|[\t ]+$/g, "");
      if (/[\0\r\n]/.test(value)) throw new TypeError("Invalid header value");
      this.#values.set(name, value);
    }

    append(name, value) {
      const previous = this.get(name);
      this.set(name, previous === null ? value : `${previous}, ${value}`);
    }

    get(name) { return this.#values.get(this.#name(name)) ?? null; }
    has(name) { return this.#values.has(this.#name(name)); }
    delete(name) { this.#values.delete(this.#name(name)); }
    entries() { return this.#values.entries(); }
    keys() { return this.#values.keys(); }
    values() { return this.#values.values(); }
    [Symbol.iterator]() { return this.entries(); }
    forEach(callback, thisArg) {
      for (const [name, value] of this) callback.call(thisArg, value, name, this);
    }
  }

  class FetchResponse {
    #bytes;
    #used = false;

    constructor({ metadata, bytes }, method, redirect) {
      const [code, redirects, url, ...headerLines] = metadata.split("\n");
      const status = Number(code);
      if (!Number.isInteger(status) || status < 100 || status > 599)
        throw new TypeError("Invalid HTTP response");
      if (redirect === "error" && [301, 302, 303, 307, 308].includes(status))
        throw new TypeError("HTTP redirect refused");
      this.status = status;
      this.statusText = "";
      this.ok = status >= 200 && status < 300;
      this.url = url;
      this.redirected = Number(redirects) > 0;
      this.headers = new Headers(
        Object.entries(JSON.parse(headerLines.join("\n"))).flatMap(
          ([name, values]) => values.map(value => [name, value]),
        ),
      );
      this.#bytes = method === "HEAD" || [204, 205, 304].includes(status) ? null : bytes;
    }

    get bodyUsed() { return this.#used; }

    #consume() {
      if (this.#used) throw new TypeError("Response body already consumed");
      if (!this.#bytes) return new ArrayBuffer(0);
      this.#used = true;
      return this.#bytes;
    }

    async arrayBuffer() { return this.#consume(); }
    async text() {
      const bytes = this.#consume();
      return bytes.byteLength ? decode(bytes) : "";
    }
    async json() { return JSON.parse(await this.text()); }
  }

  async function fetch(input, options = {}) {
    const url = String(input);
    let method = String(options.method ?? "GET");
    if (/^(delete|get|head|options|post|put)$/i.test(method)) method = method.toUpperCase();
    if (!token.test(method) || /^(connect|trace|track)$/i.test(method))
      throw new TypeError("Invalid HTTP method");
    const redirect = options.redirect ?? "follow";
    if (!["follow", "manual", "error"].includes(redirect))
      throw new TypeError("Invalid redirect mode");
    const headers = new Headers(options.headers);
    const body = options.body;
    if (body != null) {
      if (method === "GET" || method === "HEAD")
        throw new TypeError("GET and HEAD cannot have a request body");
      if (typeof body !== "string") throw new TypeError("Expected a string request body");
      if (!headers.has("content-type")) headers.set("content-type", "text/plain;charset=UTF-8");
    }
    const raw = await start(url, method, [...headers].map(([name, value]) => `${name}:${value}`).join("\n"),
      body ?? "", redirect === "follow");
    return new FetchResponse(raw, method, redirect);
  }

  return { Headers, fetch };
})();
