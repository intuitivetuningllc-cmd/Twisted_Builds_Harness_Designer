# Catalog distribution review

The release check in `cmake/CheckCatalogDistribution.cmake` requires each packaged resource to have a documented approval and an exact LF-normalized SHA-256 match. It also checks each pack's distribution decision. The local audit in `tools/audit_distribution.py` checks all embedded paths, pack digests and source references. Run it with a private report directory under `build`.

## Project files cleared for redistribution

The empty factory-library object and empty photo index contain zero rows and zero images. The two project Help indexes contain application messages, source locations and in-house explanations. Their exact bytes match the tracked revisions named in the register. The project license covers the original Help material. Approval applies to those four digests only. [Project license](../LICENSE)

## Remaining catalog review

The 44 pack files, 94 device definitions, three supporting catalog references and catalog manifest remain private. The register contains no publisher authorization for the third-party materials in this set. The manifest depends on approval of the listed packs. The audit names the source domains, reference URLs, device definitions, provenance and specific release conditions for each file.

US copyright treatment distinguishes factual information from expressive text, illustrations and original compilations. The source terms and jurisdiction of a database can impose additional requirements. A citation alone establishes a reference, and a manufacturer drawing can contain protected expression. For each hold, document permission covering the relevant material and distribution scope or independently review a replacement built from permitted information. [US Copyright Office, Circular 33](https://www.copyright.gov/circs/circ33.pdf) · [17 USC §103](https://www.law.cornell.edu/uscode/text/17/103) · [EU database directive](https://eur-lex.europa.eu/eli/dir/1996/9/oj/eng)

TE permits personal storage and references and restricts redistribution of its text and graphics. ProWire requires written permission for systematic compilation from its site. The MilSpecWiring sales terms provide no applicable grant for the catalog. The audit identifies each affected resource using its source domains. [TE copyright](https://www.te.com/en/policies-agreements/copyright.html) · [ProWire terms, section 8](https://www.prowireusa.com/terms) · [MilSpecWiring terms](https://www.milspecwiring.com/Terms-and-Conditions_ep_2-1.html)

MoTeC requires consent for distribution beyond its limited personal use permission. Panduit requires written permission to reuse or distribute site text and graphics. HellermannTyton's regional notice permits a limited personal or research copy. Confirm the applicable territory and specific product scope. These findings apply to the cited material, with any additional licensing evidence reviewed separately. [MoTeC terms](https://www.motec.com.au/site/information) · [Panduit legal information](https://www.panduit.com/en/legal-information.html) · [HellermannTyton notice](https://www.hellermanntyton.com/sg/terms-and-conditions)

The private resource directory is a local copy for use with the native application. Keep it outside any outgoing source tree, release archive or app installer. The existing user library and projects use their own paths. A private resource directory does not provide release approval.
