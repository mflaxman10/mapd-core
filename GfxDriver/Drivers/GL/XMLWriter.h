#ifndef GLSANDBOX_XML_WRITER_H
#define GLSANDBOX_XML_WRITER_H

#define HEADER "<?xml version=\"1.0\" encoding=\"utf-8\"?>\n"
#define INDENT "  "
#define NEWLINE "\n"

#include <iostream>
#include <stack>
#include <string>

class XMLWriter {
 public:
  XMLWriter(std::ostream& os) : _os(os), _tag_open(false), _new_line(true) {
    os << HEADER;
  }
  ~XMLWriter() {}

  void setPrefix(const std::string& s) { _prefix = s; }

  XMLWriter& emptyElt(const char* tag) {
    this->closeTag();
    if (_elt_stack.size() > 0) {
      _os << NEWLINE;
    }
    this->indent();
    this->_os << "<" << tag << "/>";
    _new_line = true;
    return *this;
  }

  XMLWriter& openElt(const char* tag, bool newline = true) {
    this->closeTag();
    if (newline) {
      if (_elt_stack.size() > 0) {
        _os << NEWLINE;
      }
      this->indent();
    }
    this->_os << "<" << tag;
    _elt_stack.push(tag);
    _tag_open = true;
    _new_line = false;
    return *this;
  }

  XMLWriter& closeElt(bool newline = true) {
    // this->closeTag();
    std::string elt = _elt_stack.top();
    this->_elt_stack.pop();
    if (_new_line && newline) {
      _os << NEWLINE;
      this->indent();
      //			new_line = true;
    }
    _new_line = true;
    if (_tag_open) {
      this->_os << "/>";
      _tag_open = false;
    } else {
      this->_os << "</" << elt << ">";
    }
    return *this;
  }

  XMLWriter& closeAll() {
    while (_elt_stack.size()) {
      this->closeElt();
    }
    return *this;
  }

  XMLWriter& attr(const char* key, const char* val) {
    this->_os << " " << _prefix << key << "=\"";
    this->write_escape(val);
    this->_os << "\"";
    return *this;
  }

  XMLWriter& attr(const char* key, const std::string& val) {
    return attr(key, val.c_str());
  }

  XMLWriter& content(const char* val) {
    this->closeTag();
    this->write_escape(val);
    return *this;
  }

  XMLWriter& content(const std::string& val) { return content(val.c_str()); }

 private:
  std::ostream& _os;
  bool _tag_open;
  bool _new_line;
  std::string _prefix;
  std::stack<std::string> _elt_stack;

  inline void closeTag() {
    if (_tag_open) {
      this->_os << ">";
      _tag_open = false;
    }
  }

  inline void indent() {
    for (size_t i = 0; i < _elt_stack.size(); i++) {
      _os << (INDENT);
    }
  }

  inline void write_escape(const char* str) {
    for (; *str; str++) {
      switch (*str) {
        case '&':
          _os << "&amp;";
          break;
        case '<':
          _os << "&lt;";
          break;
        case '>':
          _os << "&gt;";
          break;
        case '\'':
          _os << "&apos;";
          break;
        case '"':
          _os << "&quot;";
          break;
        default:
          _os.put(*str);
          break;
      }
    }
  }
};

#endif /* !XML_WRITER_HPP */
