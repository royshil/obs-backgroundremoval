# SPDX-FileCopyrightText: 2026 Kaito Udagawa <umireon@kaito.tokyo>
#
# SPDX-License-Identifier: Apache-2.0

param (
	[Parameter(Mandatory)]
	[string] $LiteralPath
)

$ErrorActionPreference = 'Stop'

$signature = Get-AuthenticodeSignature -LiteralPath $LiteralPath
$certificate = $signature.SignerCertificate
Write-Host "File: $(Split-Path -Leaf $LiteralPath)"
Write-Host "Signer: $($certificate.Subject)"
Write-Host "Thumbprint: $($certificate.Thumbprint)"

if ($signature.Status -ne 'Valid' -or -not $signature.TimeStamperCertificate) {
	throw "Expected a valid Authenticode signature with a timestamp: $($signature.Status) $($signature.StatusMessage)"
}

# Compare the subject fields that remain stable across certificate renewals.
$expected = @{
	'2.5.4.3' = 'KAITO UDAGAWA' # CN
	'2.5.4.10' = 'KAITO UDAGAWA' # O
	'2.5.4.6' = 'JP' # C
}
$subject = @{}
foreach ($rdn in $certificate.SubjectName.EnumerateRelativeDistinguishedNames()) {
	$subject[$rdn.GetSingleElementType().Value] = $rdn.GetSingleElementValue()
}
foreach ($oid in $expected.Keys) {
	if ($subject[$oid] -cne $expected[$oid]) {
		throw "Unexpected signer for $($LiteralPath): $($certificate.Subject)"
	}
}
