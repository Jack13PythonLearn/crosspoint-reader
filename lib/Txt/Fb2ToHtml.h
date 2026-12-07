#pragma once

#include <HalStorage.h>
#include <expat.h>

#include <cstring>
#include <string_view>

namespace fb2 {
inline constexpr char cacheTag[] = "<!-- crosspoint-fb2-v1 -->";

struct HtmlStream {
  XML_Parser parser;
  Print& output;
  unsigned depth = 0;
  unsigned bodyDepth = 0;
  unsigned titleDepth = 0;
  bool validRoot = false;
  bool sawBody = false;
  bool failed = false;

  void write(std::string_view text) {
    if (!failed && !text.empty() && output.write(reinterpret_cast<const uint8_t*>(text.data()), text.size()) != text.size()) {
      failed = true;
      XML_StopParser(parser, XML_FALSE);
    }
  }

  static const char* htmlTag(std::string_view name) {
    if (name == "title") return "h2";
    if (name == "subtitle") return "h3";
    if (name == "strong") return "strong";
    if (name == "emphasis") return "em";
    if (name == "strikethrough") return "s";
    if (name == "sub") return "sub";
    if (name == "sup") return "sup";
    if (name == "code") return "code";
    if (name == "p") return "p";
    if (name == "v") return "p";
    if (name == "cite" || name == "epigraph") return "blockquote";
    return nullptr;
  }

  void tag(const char* name, bool end) {
    write(end ? "</" : "<");
    write(name);
    write(">");
  }

  static void start(void* data, const char* name, const char**) {
    auto& self = *static_cast<HtmlStream*>(data);
    ++self.depth;
    if (self.depth == 1) self.validRoot = std::strcmp(name, "FictionBook") == 0;
    if (self.depth == 2 && std::strcmp(name, "body") == 0) {
      self.bodyDepth = self.depth;
      self.sawBody = true;
    } else if (self.bodyDepth) {
      if (std::strcmp(name, "empty-line") == 0) self.write("<br/>");
      if (std::strcmp(name, "title") == 0) self.titleDepth = self.depth;
      if (self.titleDepth && std::strcmp(name, "p") == 0) {
        self.write("<br/>");
      } else if (const char* mapped = htmlTag(name)) {
        self.tag(mapped, false);
      }
    }
  }

  static void end(void* data, const char* name) {
    auto& self = *static_cast<HtmlStream*>(data);
    if (self.bodyDepth == self.depth) {
      self.bodyDepth = 0;
    } else if (self.bodyDepth) {
      if (!(self.titleDepth && std::strcmp(name, "p") == 0)) {
        if (const char* mapped = htmlTag(name)) self.tag(mapped, true);
      }
      if (self.titleDepth == self.depth) self.titleDepth = 0;
    }
    --self.depth;
  }

  static void characters(void* data, const char* text, int length) {
    auto& self = *static_cast<HtmlStream*>(data);
    if (!self.bodyDepth) return;
    int start = 0;
    for (int i = 0; i < length && !self.failed; ++i) {
      const char* entity = text[i] == '&' ? "&amp;" : text[i] == '<' ? "&lt;" : text[i] == '>' ? "&gt;" : nullptr;
      if (!entity) continue;
      self.write(std::string_view(text + start, i - start));
      self.write(entity);
      start = i + 1;
    }
    if (!self.failed) self.write(std::string_view(text + start, length - start));
  }
};

// Feeds Expat from either a plain file or the existing ZIP inflater.
class XmlSink final : public Print {
 public:
  explicit XmlSink(HtmlStream& context) : context(context) {}

  size_t write(uint8_t byte) override { return write(&byte, 1); }

  size_t write(const uint8_t* bytes, size_t count) override {
    if (context.failed || count > maxChunkSize) return 0;
    if (XML_Parse(context.parser, reinterpret_cast<const char*>(bytes), static_cast<int>(count), XML_FALSE) !=
        XML_STATUS_OK) {
      context.failed = true;
      return 0;
    }
    return count;
  }

  static constexpr size_t maxChunkSize = 4096;

 private:
  HtmlStream& context;
};

template <typename Feed>
bool stream(Print& output, Feed&& feed) {
  XML_Parser parser = XML_ParserCreate(nullptr);
  if (!parser) return false;

  HtmlStream context{parser, output};
  XML_SetUserData(parser, &context);
  XML_SetElementHandler(parser, HtmlStream::start, HtmlStream::end);
  XML_SetCharacterDataHandler(parser, HtmlStream::characters);
  XML_SetStartDoctypeDeclHandler(parser, [](void* data, const char*, const char*, const char*, int) {
    auto& self = *static_cast<HtmlStream*>(data);
    self.failed = true;
    XML_StopParser(self.parser, XML_FALSE);
  });

  context.write(cacheTag);
  context.write("<html xmlns=\"http://www.w3.org/1999/xhtml\"><head><title>FB2</title></head><body>");
  XmlSink sink(context);
  const bool valid = !context.failed && feed(sink) &&
                     XML_Parse(parser, "", 0, XML_TRUE) == XML_STATUS_OK && context.validRoot && context.sawBody;
  if (valid) context.write("</body></html>");
  XML_ParserFree(parser);
  return valid && !context.failed;
}

inline bool streamFile(HalFile& source, Print& output) {
  return stream(output, [&source](Print& sink) {
    uint8_t buffer[1024];
    size_t remaining = source.size();
    while (remaining > 0) {
      const int count = source.read(buffer, remaining < sizeof(buffer) ? remaining : sizeof(buffer));
      if (count <= 0 || sink.write(buffer, count) != static_cast<size_t>(count)) return false;
      remaining -= count;
    }
    return true;
  });
}
}  // namespace fb2
