// clang -std=c23 -O2 -Wall -Wextra -Werror tests/contacts_win_core_test.c -o .build/contacts_win_core_test
// Pure parser checks for Windows Contacts (.contact XML and vCard 2.1/3.0). No Win32 or filesystem.
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../libs/switchblade_host/win/contacts_win_core.h"

static void assert_eq(const char *got, const char *want, const char *what) {
    const char *g = got ? got : "";
    if (strcmp(g, want) != 0) {
        fprintf(stderr, "FAIL (%s)\n--- got ---\n%s\n--- want ---\n%s\n", what, g, want);
        abort();
    }
}

static void test_contact_xml_schema_fields(void) {
    static const char xml[] =
        "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
        "<c:contact c:Version=\"1\" xmlns:c=\"http://schemas.microsoft.com/Contact\">\n"
        "  <c:DateCollection>\n"
        "    <c:Date c:ElementID=\"0\"><c:Value>2015-08-20T00:00:00Z</c:Value>\n"
        "      <c:LabelCollection><c:Label>wab:Anniversary</c:Label></c:LabelCollection></c:Date>\n"
        "    <c:Date c:ElementID=\"1\"><c:Value>1990-05-12T00:00:00Z</c:Value>\n"
        "      <c:LabelCollection><c:Label>wab:Birthday</c:Label></c:LabelCollection></c:Date>\n"
        "  </c:DateCollection>\n"
        "  <c:NameCollection><c:Name c:ElementID=\"2\"><c:NickName>Annie</c:NickName>"
        "<c:FormattedName>Ann Example</c:FormattedName>\n"
        "    <c:FamilyName>Example</c:FamilyName><c:GivenName>Ann</c:GivenName></c:Name></c:NameCollection>\n"
        "  <c:PhysicalAddressCollection><c:PhysicalAddress c:ElementID=\"3\">"
        "<c:Country>USA</c:Country><c:PostalCode>98052</c:PostalCode>\n"
        "    <c:Region>WA</c:Region><c:Locality>Redmond</c:Locality><c:Street>1 Main St</c:Street>\n"
        "    <c:LabelCollection><c:Label>Business</c:Label></c:LabelCollection>"
        "</c:PhysicalAddress></c:PhysicalAddressCollection>\n"
        "  <c:PhoneNumberCollection><c:PhoneNumber c:ElementID=\"4\"><c:Number>425 555 0100</c:Number>\n"
        "    <c:LabelCollection><c:Label>Cellular</c:Label></c:LabelCollection>"
        "</c:PhoneNumber></c:PhoneNumberCollection>\n"
        "  <c:PositionCollection><c:Position c:ElementID=\"5\">"
        "<c:Company>Contoso</c:Company><c:JobTitle>Engineer</c:JobTitle>\n"
        "    <c:LabelCollection><c:Label>Business</c:Label></c:LabelCollection>"
        "</c:Position></c:PositionCollection>\n"
        "</c:contact>\n";

    SbOut out;
    sb_out_init(&out);
    sb_contact_from_xml(xml, "card", &out);
    assert_eq(
        out.p,
        "C\tcard\tAnn Example\tAnn\tExample\tAnnie\tContoso\tEngineer\t1990\t5\t12\tcard\n"
        "P\tcellular\t425 555 0100\n"
        "A\tbusiness\t1 Main St\\nRedmond, WA 98052\\nUSA\n",
        "contact xml schema fields");
    free(out.p);
}

static void test_contact_xml_anniversary_org_and_modifiers(void) {
    static const char xml[] =
        "<c:contact xmlns:c=\"http://schemas.microsoft.com/Contact\">"
        "  <c:DateCollection><c:Date><c:Value>2018-09-01T00:00:00Z</c:Value>"
        "    <c:LabelCollection><c:Label>wab:Anniversary</c:Label></c:LabelCollection></c:Date></c:DateCollection>"
        "  <c:NameCollection><c:Name><c:FormattedName>Pat Sample</c:FormattedName></c:Name></c:NameCollection>"
        "  <c:PositionCollection><c:Position/>"
        "    <c:Position><c:Organization>IEEE</c:Organization><c:JobTitle>Fellow</c:JobTitle></c:Position>"
        "  </c:PositionCollection>"
        "  <c:EmailAddressCollection><c:EmailAddress><c:Address>pat@example.org</c:Address>"
        "    <c:Type>SMTP</c:Type>"
        "    <c:LabelCollection><c:Label>Preferred</c:Label><c:Label>Personal</c:Label></c:LabelCollection>"
        "  </c:EmailAddress></c:EmailAddressCollection>"
        "  <c:PhoneNumberCollection><c:PhoneNumber><c:Number>555 0199</c:Number>"
        "    <c:LabelCollection><c:Label>Preferred</c:Label><c:Label>Voice</c:Label><c:Label>Personal</c:Label></c:LabelCollection>"
        "  </c:PhoneNumber></c:PhoneNumberCollection>"
        "</c:contact>";

    SbOut out;
    sb_out_init(&out);
    sb_contact_from_xml(xml, "pat.contact", &out);
    assert_eq(
        out.p,
        "C\tpat.contact\tPat Sample\t\t\t\tIEEE\tFellow\t0\t0\t0\tpat.contact\n"
        "E\tpersonal\tpat@example.org\n"
        "P\tpersonal\t555 0199\n",
        "contact xml anniversary ignored, text org, label modifiers");
    free(out.p);
}

static void test_contact_xml_entity_spacing(void) {
    static const char xml[] =
        "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
        "<c:contact c:Version=\"1\" xmlns:c=\"http://schemas.microsoft.com/Contact\">\n"
        "  <c:NameCollection><c:Name c:ElementID=\"1\">"
        "    <c:FormattedName>Tom &amp; Ann Lee</c:FormattedName>"
        "    <c:NickName>Ann &quot;Annie&quot; Lee</c:NickName>"
        "  </c:Name></c:NameCollection>\n"
        "  <c:PositionCollection><c:Position>"
        "    <c:Company>  Tom  \n  &#38;   Ann  </c:Company>"
        "    <c:JobTitle>R&amp;D &lt;Lead&gt; &#x26; Ops</c:JobTitle>"
        "  </c:Position></c:PositionCollection>\n"
        "  <c:PhysicalAddressCollection>"
        "    <c:PhysicalAddress c:ElementID=\"2\"><c:Country>USA</c:Country><c:PostalCode>98052</c:PostalCode>"
        "      <c:Street>5th &amp; Main St</c:Street></c:PhysicalAddress>"
        "    <c:PhysicalAddress c:ElementID=\"3\"><c:Street>AT&amp;T Way</c:Street></c:PhysicalAddress>"
        "  </c:PhysicalAddressCollection>\n"
        "</c:contact>\n";

    SbOut out;
    sb_out_init(&out);
    sb_contact_from_xml(xml, "tom.contact", &out);
    assert_eq(
        out.p,
        "C\ttom.contact\tTom & Ann Lee\t\t\tAnn \"Annie\" Lee\tTom & Ann\tR&D <Lead> & Ops\t0\t0\t0\ttom.contact\n"
        "A\taddress\t5th & Main St\\n 98052\\nUSA\n"
        "A\taddress\tAT&T Way\n",
        "contact xml entity spacing");
    free(out.p);

    // Unknown entities and whitespace character references must not produce double or leading spaces.
    const char *ws = " &#32; Tom &#32; &bogus; Ann &#10; ";
    char *decoded = sb_xml_text_range(ws, ws + strlen(ws));
    assert_eq(decoded, "Tom Ann", "entity whitespace collapse");
    free(decoded);
}

static void test_vcard_21_quoted_printable(void) {
    static const char vcf21[] =
        "BEGIN:VCARD\r\n"
        "VERSION:2.1\r\n"
        "N;CHARSET=UTF-8;ENCODING=QUOTED-PRINTABLE:M=C3=BCller;J=C3=B6rg;;;\r\n"
        "FN;CHARSET=UTF-8;ENCODING=QUOTED-PRINTABLE:J=C3=B6rg M=C3=BCller\r\n"
        "TEL;CELL:+49 170 5550100\r\n"
        "ADR;HOME;CHARSET=UTF-8;ENCODING=QUOTED-PRINTABLE:;;Hauptstra=C3=9Fe 5=0D=0AHinterhaus;=\r\n"
        "K=C3=B6ln;;50667;Germany\r\n"
        "END:VCARD\r\n";

    static const char vcf30[] =
        "BEGIN:VCARD\n"
        "VERSION:3.0\n"
        "N:M\xC3\xBCller;J\xC3\xB6rg;;;\n"
        "FN:J\xC3\xB6rg M\xC3\xBCller\n"
        "TEL;TYPE=CELL:+49 170 5550100\n"
        "ADR;TYPE=HOME:;;Hauptstra\xC3\x9F" "e 5\\nHinterhaus;K\xC3\xB6ln;;50667;Germany\n"
        "END:VCARD\n";

    SbOut o21, o30;
    sb_out_init(&o21);
    sb_out_init(&o30);
    sb_vcard_parse(vcf21, "card.vcf", &o21);
    sb_vcard_parse(vcf30, "card.vcf", &o30);
    assert_eq(
        o21.p,
        "C\tcard.vcf\tJ\xC3\xB6rg M\xC3\xBCller\tJ\xC3\xB6rg\tM\xC3\xBCller\t\t\t\t0\t0\t0\tcard.vcf\n"
        "P\tmobile\t+49 170 5550100\n"
        "A\thome\tHauptstra\xC3\x9F" "e 5\\nHinterhaus\\nK\xC3\xB6ln 50667\\nGermany\n",
        "vcard 2.1 quoted-printable");
    assert_eq(o21.p, o30.p, "vcard 2.1 matches vcard 3.0 control");
    free(o21.p);
    free(o30.p);
}

static void test_vcard_21_qp_edge_cases(void) {
    // Bare QUOTED-PRINTABLE, multi-line wrap (LF only), lowercase hex, encoded semicolon (=3B)
    // and equals (=3D), leading space preserved after soft break, and non-QP trailing '=' untouched.
    static const char vcf[] =
        "BEGIN:VCARD\n"
        "VERSION:2.1\n"
        "FN;QUOTED-PRINTABLE:Caf=c3=a9=\n"
        " de=\n"
        " Flore =3D 1\n"
        "ORG;ENCODING=QUOTED-PRINTABLE:A=3BB;Dept\n"
        "TITLE:a=\n"
        "TEL;HOME:555-0100\n"
        "END:VCARD\n";

    SbOut out;
    sb_out_init(&out);
    sb_vcard_parse(vcf, "edge.vcf", &out);
    assert_eq(
        out.p,
        "C\tedge.vcf\tCaf\xC3\xA9 de Flore = 1\t\t\t\tA;B\ta=\t0\t0\t0\tedge.vcf\n"
        "P\thome\t555-0100\n",
        "vcard 2.1 qp edge cases");
    free(out.p);
}

static void test_vcard_21_bare_labels(void) {
    static const char vcf21[] =
        "BEGIN:VCARD\n"
        "VERSION:2.1\n"
        "N:Lee;Ann;;;\n"
        "FN:Ann Lee\n"
        "EMAIL;PREF;INTERNET:ann@example.com\n"
        "EMAIL;INTERNET;WORK:ann@example.org\n"
        "TEL;CELL:+1 425 555 0100\n"
        "TEL;WORK;VOICE:+1 425 555 0101\n"
        "TEL;HOME:+1 425 555 0102\n"
        "TEL;PREF;VOICE;FAX:+1 425 555 0103\n"
        "ADR;HOME:;;1 Main St;Redmond;WA;98052;USA\n"
        "END:VCARD\n";

    static const char vcf30[] =
        "BEGIN:VCARD\n"
        "VERSION:3.0\n"
        "N:Lee;Ann;;;\n"
        "FN:Ann Lee\n"
        "EMAIL;TYPE=PREF,INTERNET:ann@example.com\n"
        "EMAIL;TYPE=INTERNET,WORK:ann@example.org\n"
        "TEL;TYPE=CELL:+1 425 555 0100\n"
        "TEL;TYPE=WORK,VOICE:+1 425 555 0101\n"
        "TEL;TYPE=\"HOME\":+1 425 555 0102\n"
        "TEL;TYPE=PREF;TYPE=VOICE;TYPE=FAX:+1 425 555 0103\n"
        "ADR;TYPE=HOME:;;1 Main St;Redmond;WA;98052;USA\n"
        "END:VCARD\n";

    SbOut o21, o30;
    sb_out_init(&o21);
    sb_out_init(&o30);
    sb_vcard_parse(vcf21, "ann.vcf", &o21);
    sb_vcard_parse(vcf30, "ann.vcf", &o30);
    assert_eq(
        o21.p,
        "C\tann.vcf\tAnn Lee\tAnn\tLee\t\t\t\t0\t0\t0\tann.vcf\n"
        "E\temail\tann@example.com\n"
        "E\twork\tann@example.org\n"
        "P\tmobile\t+1 425 555 0100\n"
        "P\twork\t+1 425 555 0101\n"
        "P\thome\t+1 425 555 0102\n"
        "P\tfax\t+1 425 555 0103\n"
        "A\thome\t1 Main St\\nRedmond, WA 98052\\nUSA\n",
        "vcard 2.1 bare labels");
    assert_eq(o21.p, o30.p, "vcard 2.1 labels match vcard 3.0 control");
    free(o21.p);
    free(o30.p);
}

static void test_vcard_apple_omit_year(void) {
    static const struct {
        const char *bday;
        const char *want_ymd;
        const char *what;
    } cases[] = {
        { "BDAY:--0315", "0\t3\t15", "vcard yearless --0315" },
        { "BDAY;X-APPLE-OMIT-YEAR=1604:1604-03-15", "0\t3\t15", "apple omit year 1604" },
        { "BDAY;VALUE=date;x-apple-omit-year=\"1604\":16040315", "0\t3\t15", "apple omit year quoted compact" },
        { "BDAY;X-APPLE-OMIT-YEAR=1604:1990-03-15", "1990\t3\t15", "apple omit year mismatch keeps real year" },
        { "BDAY:1990-03-15", "1990\t3\t15", "real birth year kept" },
        { "BDAY:1604-03-15", "1604\t3\t15", "1604 without omit parameter kept" },
    };
    for (size_t i = 0u; i < sizeof(cases) / sizeof(cases[0]); i++) {
        char card[256];
        char want[256];
        snprintf(card, sizeof(card),
                 "BEGIN:VCARD\r\nVERSION:3.0\r\nN:Example;Ann;;;\r\nFN:Ann Example\r\n%s\r\nEND:VCARD\r\n",
                 cases[i].bday);
        snprintf(want, sizeof(want),
                 "C\tann.vcf\tAnn Example\tAnn\tExample\t\t\t\t%s\tann.vcf\n",
                 cases[i].want_ymd);
        SbOut out;
        sb_out_init(&out);
        sb_vcard_parse(card, "ann.vcf", &out);
        assert_eq(out.p, want, cases[i].what);
        free(out.p);
    }
}

static void test_vcard_address_pobox_and_extended(void) {
    static const char vcf[] =
        "BEGIN:VCARD\r\n"
        "VERSION:3.0\r\n"
        "N:Example;Ann;;;\r\n"
        "FN:Ann Example\r\n"
        "ADR;TYPE=WORK:;Suite 500;1 Main St;Redmond;WA;98052;USA\r\n"
        "ADR;TYPE=HOME:PO Box 42;;;Redmond;WA;98052;USA\r\n"
        "ADR;TYPE=POSTAL:PO Box 9;Floor 3;10 Oak Ave;Seattle;WA;98101;USA\r\n"
        "ADR;TYPE=OTHER:PO Box 7;;;;;;\r\n"
        "END:VCARD\r\n";

    SbOut out;
    sb_out_init(&out);
    sb_vcard_parse(vcf, "ann.vcf", &out);
    assert_eq(
        out.p,
        "C\tann.vcf\tAnn Example\tAnn\tExample\t\t\t\t0\t0\t0\tann.vcf\n"
        "A\twork\t1 Main St\\nSuite 500\\nRedmond, WA 98052\\nUSA\n"
        "A\thome\tPO Box 42\\nRedmond, WA 98052\\nUSA\n"
        "A\tpostal\t10 Oak Ave\\nFloor 3\\nPO Box 9\\nSeattle, WA 98101\\nUSA\n"
        "A\tother\tPO Box 7\n",
        "vcard address po box and extended");
    free(out.p);
}

static void test_contact_xml_address_pobox_and_extended(void) {
    static const char xml[] =
        "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
        "<c:contact c:Version=\"1\" xmlns:c=\"http://schemas.microsoft.com/Contact\">"
        "<c:NameCollection><c:Name><c:FormattedName>Ann Example</c:FormattedName>"
        "<c:FamilyName>Example</c:FamilyName><c:GivenName>Ann</c:GivenName></c:Name></c:NameCollection>"
        "<c:PhysicalAddressCollection>"
        "<c:PhysicalAddress><c:Country>USA</c:Country><c:PostalCode>98052</c:PostalCode>"
        "<c:Region>WA</c:Region><c:Locality>Redmond</c:Locality>"
        "<c:Street>1 Main St</c:Street><c:ExtendedAddress>Suite 500</c:ExtendedAddress>"
        "<c:LabelCollection><c:Label>Business</c:Label></c:LabelCollection></c:PhysicalAddress>"
        "<c:PhysicalAddress><c:Country>USA</c:Country><c:PostalCode>98052</c:PostalCode>"
        "<c:Region>WA</c:Region><c:Locality>Redmond</c:Locality>"
        "<c:POBox>PO Box 42</c:POBox>"
        "<c:LabelCollection><c:Label>Personal</c:Label></c:LabelCollection></c:PhysicalAddress>"
        "</c:PhysicalAddressCollection></c:contact>\n";

    static const char box_only[] =
        "<c:contact xmlns:c=\"http://schemas.microsoft.com/Contact\">"
        "<c:NameCollection><c:Name><c:FormattedName>Ann Example</c:FormattedName></c:Name></c:NameCollection>"
        "<c:PhysicalAddressCollection><c:PhysicalAddress><c:POBox>PO Box 42</c:POBox>"
        "<c:LabelCollection><c:Label>Personal</c:Label></c:LabelCollection>"
        "</c:PhysicalAddress></c:PhysicalAddressCollection></c:contact>";

    SbOut out, box_out;
    sb_out_init(&out);
    sb_out_init(&box_out);
    sb_contact_from_xml(xml, "ann.contact", &out);
    sb_contact_from_xml(box_only, "box-only.contact", &box_out);
    assert_eq(
        out.p,
        "C\tann.contact\tAnn Example\tAnn\tExample\t\t\t\t0\t0\t0\tann.contact\n"
        "A\tbusiness\t1 Main St\\nSuite 500\\nRedmond, WA 98052\\nUSA\n"
        "A\tpersonal\tPO Box 42\\nRedmond, WA 98052\\nUSA\n",
        "contact xml address po box and extended");
    assert_eq(
        box_out.p,
        "C\tbox-only.contact\tAnn Example\t\t\t\t\t\t0\t0\t0\tbox-only.contact\n"
        "A\tpersonal\tPO Box 42\n",
        "contact xml po box only");
    free(out.p);
    free(box_out.p);
}

static void test_vcard_21_charsets(void) {
    static const char latin1_vcf[] =
        "BEGIN:VCARD\r\n"
        "VERSION:2.1\r\n"
        "N;CHARSET=ISO-8859-1;ENCODING=QUOTED-PRINTABLE:M=FCller;J=F6rg;;;\r\n"
        "FN;CHARSET=ISO-8859-1;ENCODING=QUOTED-PRINTABLE:J=F6rg M=FCller\r\n"
        "ORG;CHARSET=\"latin1\";ENCODING=QUOTED-PRINTABLE:Caf=E9 GmbH;R&D\r\n"
        "ADR;HOME;CHARSET=ISO-8859-1;ENCODING=QUOTED-PRINTABLE:;;Stra=DFe 5;K=F6ln;;50667;Germany\r\n"
        "END:VCARD\r\n";

    static const char utf8_vcf[] =
        "BEGIN:VCARD\r\n"
        "VERSION:2.1\r\n"
        "N;CHARSET=UTF-8;ENCODING=QUOTED-PRINTABLE:M=C3=BCller;J=C3=B6rg;;;\r\n"
        "FN;CHARSET=UTF-8;ENCODING=QUOTED-PRINTABLE:J=C3=B6rg M=C3=BCller\r\n"
        "ORG;CHARSET=UTF-8;ENCODING=QUOTED-PRINTABLE:Caf=C3=A9 GmbH;R&D\r\n"
        "ADR;HOME;CHARSET=UTF-8;ENCODING=QUOTED-PRINTABLE:;;Stra=C3=9Fe 5;K=C3=B6ln;;50667;Germany\r\n"
        "END:VCARD\r\n";

    SbOut ol, ou;
    sb_out_init(&ol);
    sb_out_init(&ou);
    sb_vcard_parse(latin1_vcf, "joerg.vcf", &ol);
    sb_vcard_parse(utf8_vcf, "joerg.vcf", &ou);
    assert_eq(ol.p, ou.p, "vcard 2.1 iso-8859-1 matches utf-8");
    free(ol.p);
    free(ou.p);

    static const char cp1252_and_latin9[] =
        "BEGIN:VCARD\r\n"
        "VERSION:2.1\r\n"
        "FN;CHARSET=WINDOWS-1252;ENCODING=QUOTED-PRINTABLE:O=92Neill =80 C=9Cur =E9\r\n"
        "TITLE;CHARSET=ISO-8859-15;ENCODING=QUOTED-PRINTABLE:=A6=BD=A4\r\n"
        "NICKNAME;CHARSET=ISO-8859-1:J\xF6rg\r\n"
        "ORG;CHARSET=ISO-8859-1:J\xC3\xB6rg AG\r\n"
        "END:VCARD\r\n";

    SbOut oc;
    sb_out_init(&oc);
    sb_vcard_parse(cp1252_and_latin9, "mix.vcf", &oc);
    assert_eq(
        oc.p,
        "C\tmix.vcf\tO\xE2\x80\x99Neill \xE2\x82\xAC C\xC5\x93ur \xC3\xA9\t\t\t"
        "J\xC3\xB6rg\tJ\xC3\xB6rg AG\t\xC5\xA0\xC5\x93\xE2\x82\xAC\t0\t0\t0\tmix.vcf\n",
        "vcard 2.1 cp1252, latin9, raw latin1, and no double-encoding");
    free(oc.p);

    // Truncation must never leave a split UTF-8 sequence.
    char small[4] = { (char)0xF6, (char)0xFC, 0, 0 };
    sb_vcard_transcode_inplace(small, sizeof(small), SB_VCARD_CS_LATIN1, true);
    assert_eq(small, "\xC3\xB6", "charset transcode stops on code point boundary");
}

int main(void) {
    test_contact_xml_schema_fields();
    test_contact_xml_anniversary_org_and_modifiers();
    test_contact_xml_entity_spacing();
    test_vcard_21_quoted_printable();
    test_vcard_21_qp_edge_cases();
    test_vcard_21_bare_labels();
    test_vcard_apple_omit_year();
    test_vcard_address_pobox_and_extended();
    test_contact_xml_address_pobox_and_extended();
    test_vcard_21_charsets();
    puts("contacts_win_core_test: ok");
    return 0;
}
