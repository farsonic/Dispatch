/*
 * xml.h - a small XML reader for what DAV servers answer (CalDAV, CardDAV: RFC 4918's multistatus):
 * a tree of elements with namespace-aware names, the character data inside each (entities,
 * character references and CDATA decoded). Read as hostile: bounded (DN_XML_MAX bytes, 100,000
 * elements, 32 levels, names of 256 bytes, 64 namespaces), a DTD, an entity it doesn't know, an
 * undefined prefix, a tag left open or a second root fail the whole document. Of the attributes only
 * the namespace declarations and name="" (CalDAV's comp) are kept. After MailCraft's
 * crates/dav/src/xml.rs (its budgets and refusals; see Licenses.txt).
 * SPDX-License-Identifier: GPL-2.0-only
 */
#ifndef DN_XML_H
#define DN_XML_H

#include "dn.h"

#define DN_XML_MAX (8L * 1024 * 1024)
#define DN_NS_DAV "DAV:"
#define DN_NS_CALDAV "urn:ietf:params:xml:ns:caldav"
#define DN_NS_CARDDAV "urn:ietf:params:xml:ns:carddav"
#define DN_NS_CS "http://calendarserver.org/ns/"
#define DN_NS_APPLE "http://apple.com/ns/ical/"

typedef struct DnXmlNode {
  const char *ns;             /* its namespace ("" for none) */
  const char *name;           /* local name */
  char *text;                 /* the character data directly inside it ("" if none) */
  size_t ntext;
  char *name_attr;            /* its name="..." attribute, if any (CalDAV's <comp name="VEVENT"/>), else NULL */
  struct DnXmlNode *child, *last, *next, *parent;
} DnXmlNode;

typedef struct DnXml {
  DnXmlNode *root;
  char *nsv[64]; int nns;     /* the namespaces seen, owned here */
  long nodes;
} DnXml;

int  dn_xml_parse(const char *s, size_t n, DnXml *out);   /* DN_OK, DN_EFORMAT, DN_ELIMIT, DN_ENOMEM */
void dn_xml_free(DnXml *x);
int  dn_xml_is(const DnXmlNode *n, const char *ns, const char *name);
DnXmlNode *dn_xml_child(const DnXmlNode *n, const char *ns, const char *name);   /* the first child of that name */
DnXmlNode *dn_xml_next(const DnXmlNode *n, const char *ns, const char *name);    /* the next sibling of that name */
DnXmlNode *dn_xml_path(const DnXmlNode *n, const char *ns1, const char *name1, const char *ns2, const char *name2);   /* a child's child */
/* the text with spaces at both ends cut, into out (cap bytes, cut short if longer); "" if n NULL */
const char *dn_xml_trim(const DnXmlNode *n, char *out, size_t cap);
/* text escaped for an XML document (& < > " ') */
int  dn_xml_escape(DnBuf *out, const char *s);

#endif
