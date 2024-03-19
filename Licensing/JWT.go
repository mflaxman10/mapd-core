package main

import (
	"C"
)
import (
	"encoding/json"
	"fmt"
	"strings"

	jwt "github.com/dgrijalva/jwt-go"
)

var TestPublicKey string = ""

//export SetTestPublicKey
func SetTestPublicKey(PublicKey string) {
  TestPublicKey = PublicKey 
  if !strings.HasPrefix(TestPublicKey, "\n") {
	TestPublicKey = "\n" + TestPublicKey
  }
}

// NOTE(sy): How to generate temporary developer keys for testing:
//   openssl genrsa -out private.pem 2048
//   openssl rsa -in private.pem -outform PEM -pubout -out public.pem
// Next generate a HeavyDB license using:
//   go run Licensing/generator/mapd-key-generator.go -key private.pem -sign claims.json
// Copy the key text from public.pem into a string, below, to accept the license.

const (
	EnterprisePublicKey string = `
-----BEGIN PUBLIC KEY-----
MIIBIjANBgkqhkiG9w0BAQEFAAOCAQ8AMIIBCgKCAQEAyGTp+19TL93fo4B5ROSc
IgqGQXLwtWLK6qn3zWicz/kpoIXaK5HIzGcGFskg1mcqQxV4ayeCiloPG8yUlGGj
GTePd0zgTijSEocmPmvfttQXHq+Flvn+4m5+0X3G/OpwhK1wqgGZbhw9kNeNxcro
Tcz+WPZMD/cLORrnZgh6vEMjEsxSsJcTr4Asv2BQCcadzS/3hDcqaP5yKq0SJvTN
cvwIhWjE93LS+3ilfouiuzj8Sn2GGUT3wm6D8j18ayFjqnk5ybU4fG6SUckfI1/T
RTCa2ZlJxAnqfe3t0Hfic7Llxyu6XR/CGclmj9cSnMCffY8egwBO9CyrZN2e1X8O
fQIDAQAB
-----END PUBLIC KEY-----
`

	DesktopPublicKey string = `
-----BEGIN PUBLIC KEY-----
MIICIjANBgkqhkiG9w0BAQEFAAOCAg8AMIICCgKCAgEA6FHmSwqR6hNcM1mFlQ0V
wVqooadJoF21tMJ58BCBuU9avxk4y42qLXzzTKuGAnk/uSBxhdhmnmiIu9NI/U78
a8EimJ2jknkmRrypIG5cFKbT714bGlOP56C4DDFRozcl98aEkAYqZi0TWLOpeoZb
XihKEe/pqaTQ9LOsP2m1IpY23aug+3EAfkditJ1exyUX5UzK/qZCqNoZbpxS9ADs
Au4LOs/IjAYymLyciAFhYskhgWbFZncFaTGzcX5awoJtAMbhHiE6dCyRZhFsF5ya
RvB4o4injTcCZ0EOydnDaDEfnnMyAqg4KErV9yoWIW6k0feFyg/CYlBk5LxDb6iO
oQegiP2Ezl7CWsvRPrDb5d31QT+ABJ/qGLV9wKgVQllFqfPUpaQyCbahEUA4prYW
5Zx/WKYLV8KAXVNx2ccUg+HLr3pREReU78fuPUU7wqF5aLpgi6oYEQgZqUVCJIlZ
Aj2shckg410VYXyiBtayJBMXRJfdnNgjndUyS4SaEGy7h1kETlVfurxCCkn4gS9N
53M7TcQ8wGIZk3esKIHK/Fw/XwO37qKkW5hBQaj2MvrfOCBxROTIb1lxSg6N++xa
rAQeFqJ2NaxoPeomMTHRFGWenUS1pNXrbLs0GGaokptX+Am/pgLB951Td8vBwefP
rnvY4s890ongEKGPvMY1q28CAwEAAQ==
-----END PUBLIC KEY-----
`

	FreePublicKey string = `
-----BEGIN PUBLIC KEY-----
MIICIjANBgkqhkiG9w0BAQEFAAOCAg8AMIICCgKCAgEA3v2WIvDXXYP0qugbAfUe
hRTA+b5Bbt4p1aiXKfFvdYq3W025fFzESK6CqogD7pGVevdYc1ULSQNVpRKv/SAp
TwTBaPKm5UfgIp2Tya02OCVVIFCaJUqG2KLt6sC1DCrcJtL+4eLvrbvUaWf+wMJ1
fvF6mL89ncGXf+GIbUvSgTIzdYnFSOkDL44Do+QzHgtnRryVQB2vCSZFAznFxmD+
QGplTs62NjPYDm0TGa5m3pJz3AV71y8O0i9Vpd4qHGF+O0lbgkTOGUwSCTvvK77k
3cBRehl5Rvm0tGHlQqxf1UC5EuxwRjYARar0l5OHncCQNVk5BP+XJ+3U5pGIoXLt
wgd4y/johyl7HuEUPNWcRDNgQaIKGAwKEshv6wnzgDQFyuKwqIUyEJrncZCVt4fP
agItBnw4KsLuKJX0zOBmvZG4kqKF7habOBBk5bmGaOrMNFkPNR6Ml75RYijmLroc
uW+N+/ig5thzp9JEKyE6gAS3U3G9BqwrijeF+kM+YKBAOKx5fj+MvdKAOciKflsI
Fezwzdl3LRaQTcOycZHCaBoHKz1RWsGv8Ihfch/7shOBEqK2hXdWpQuZFf7I2S7q
jCA/ldaWW02ad/UT9IDoUnlMtHufiiMi1/PMGJjwS5Vb9Lx5K5TcqjcvwLXZ3D1m
mApIUO/n4VXs8ctPNyFrMR8CAwEAAQ==
-----END PUBLIC KEY-----
`

	// used by Thrift clients to validate server
	ServerPrivateKey string = `
-----BEGIN EC PRIVATE KEY-----
MIHcAgEBBEIBANs5jG+47WCzz9/FQHdKJT6R17XQawAZgUjwixvJyGzZV/UmQ9aS
9YOSswqjJzLkFJ9jFeFNr16qq5MiTuysCb6gBwYFK4EEACOhgYkDgYYABAEfY3p0
0be+Zk8fOhZhQVfYyQs3eczTDUB1PaG698yVZT6pc27hPMVxRA9sin+fiGeUlsyx
Kf6UClPEj13wtITS4ACcYfwSKbPQOjrmkC26dqNSNDWuPuymrolRejnjJpdE5G7u
iVlfxRIsDuCkedtLL98x0DQ7f89tlk0xln1G8SGBbQ==
-----END EC PRIVATE KEY-----
`

//	ServerPublicKey string = `
//-----BEGIN PUBLIC KEY-----
//MIGbMBAGByqGSM49AgEGBSuBBAAjA4GGAAQBH2N6dNG3vmZPHzoWYUFX2MkLN3nM
//0w1AdT2huvfMlWU+qXNu4TzFcUQPbIp/n4hnlJbMsSn+lApTxI9d8LSE0uAAnGH8
//Eimz0Do65pAtunajUjQ1rj7spq6JUXo54yaXRORu7olZX8USLA7gpHnbSy/fMdA0
//O3/PbZZNMZZ9RvEhgW0=
//-----END PUBLIC KEY-----
//`
)

type MapDClaims struct {
	Edition               string `json:"edition"`
	Issuer                string `json:"iss"`
	IsTrial               bool   `json:"is_trial"`
	NumSessions           int32  `json:"num_sessions"`
	NumGPUs               int32  `json:"num_gpus"`
	NumNodes              int32  `json:"num_nodes"`
	NotBefore             int64  `json:"nbf"`
	RemindStart           int64  `json:"remind_start"`
	SoftExpiration        int64  `json:"soft_exp"`
	ExpiresAt             int64  `json:"exp"`
	Email                 string `json:"email"`
	Company               string `json:"company"`
	Name                  string `json:"name"`
	AllowLDAP             bool   `json:"allow_ldap"`
	AllowDistributed      bool   `json:"allow_distributed"`
	AllowHA               bool   `json:"allow_ha"`
	AllowRendering        bool   `json:"allow_rendering"`
	AllowRfProp           bool   `json:"allow_rf_prop"`
	ImmerseEdition        string `json:"immerse_edition"`
	Nonce                 string `json:"nonce"`
	UserID                string `json:"uid"`
	ValidationType        string `json:"validation_type"`
	HostID                string `json:"host_id"`
	MaxReleaseVersion     string `json:"max_release_version"`
	LicenseServerHostID   string `json:"license_server_host_id"`
	LicenseServerHostname string `json:"license_server_hostname"`
	LicenseServerPort     int32  `json:"license_server_port"`
	LicenseVersion        int32  `json:"license_version"`
	jwt.StandardClaims
}

//export ValidateToken
func ValidateToken(Token string) (*C.char, *C.char) {
	enterpriseKey, err := jwt.ParseRSAPublicKeyFromPEM([]byte(EnterprisePublicKey))
	if err != nil {
		fmt.Printf("Unable to parse RSA public key: %v", err)
	}
	desktopKey, err := jwt.ParseRSAPublicKeyFromPEM([]byte(DesktopPublicKey))
	if err != nil {
		fmt.Printf("Unable to parse RSA public key: %v", err)
	}
	freeKey, err := jwt.ParseRSAPublicKeyFromPEM([]byte(FreePublicKey))
	if err != nil {
		fmt.Printf("Unable to parse RSA public key: %v", err)
	}

	claims := MapDClaims{
		Edition:               "enterprise",
		Issuer:                "HEAVYAI",
		IsTrial:               true,
		NumSessions:           -1,
		NumGPUs:               -1,
		ImmerseEdition:        "advanced",
		NumNodes:              1,
		AllowLDAP:             false,
		AllowDistributed:      false,
		AllowHA:               false,
		AllowRendering:        true,
		UserID:                "",
		ValidationType:        "",
		HostID:                "",
		LicenseServerHostID:   "",
		LicenseServerHostname: "",
		LicenseServerPort:     -1,
	}

	var jwtp jwt.Parser
	jwtp.SkipClaimsValidation = true
	token, err := jwtp.ParseWithClaims(Token, &claims, func(token *jwt.Token) (interface{}, error) {
		if TestPublicKey != "" {
			testKey, err := jwt.ParseRSAPublicKeyFromPEM([]byte(TestPublicKey))
			if err != nil {
				fmt.Printf("Unable to parse test RSA public key: %v", err)
			}
			return testKey, err
		} else {
			claims, _ := token.Claims.(*MapDClaims)
			switch strings.ToLower(claims.Edition) {
			case "free":
				return freeKey, nil
			case "desktop":
				return desktopKey, nil
			default:
				return enterpriseKey, nil
			}
		}
	})
	if err != nil {
		return nil, C.CString("Failed to parse key")
	}

	claims.Edition = strings.ToLower(claims.Edition)

	if claims.Edition == "free" {
		if claims.NumSessions == -1 {
			claims.NumSessions = 3
		}
		if claims.NumGPUs == -1 {
			claims.NumGPUs = 3
		}
	}

	if claims.Edition == "desktop" {
		if claims.NumGPUs == -1 {
			claims.NumGPUs = 0
		}
	}

	// fmt.Println("Edition: ", claims.Edition)
	// fmt.Println("Issuer: ", claims.Issuer)
	// fmt.Println("IsTrial: ", claims.IsTrial)
	// fmt.Println("NumSessions: ", claims.NumSessions)
	// fmt.Println("NumGPUs: ", claims.NumGPUs)
	// fmt.Println("NumNodes: ", claims.NumNodes)
	// fmt.Println("NotBefore: ", claims.NotBefore)
	// fmt.Println("RemindStart: ", claims.RemindStart)
	// fmt.Println("SoftExpiration: ", claims.SoftExpiration)
	// fmt.Println("ExpiresAt: ", claims.ExpiresAt)
	// fmt.Println("Email: ", claims.Email)
	// fmt.Println("Company: ", claims.Company)
	// fmt.Println("Name: ", claims.Name)
	// fmt.Println("AllowLDAP: ", claims.AllowLDAP)
	// fmt.Println("AllowDistributed: ", claims.AllowDistributed)
	// fmt.Println("AllowHA: ", claims.AllowHA)
	// fmt.Println("AllowRendering: ", claims.AllowRendering)
	// fmt.Println("AllowRfProp: ", claims.AllowRfProp)
	// fmt.Println("ImmerseEdition: ", claims.ImmerseEdition)
	// fmt.Println("Nonce: ", claims.Nonce)
	// fmt.Println("UserID: ", claims.UserID)

	b, _ := json.Marshal(claims)

	_, ok := token.Claims.(*MapDClaims)
	if !ok || !token.Valid {
		return nil, C.CString("Error validating claims: " + err.Error())
	}

	return C.CString(string(b)), nil
}

//export SignToken
func SignToken(Token, Nonce string) (*C.char, *C.char) {
	claims := MapDClaims{}

	// parse the JSON of the claims
	if err := json.Unmarshal([]byte(Token), &claims); err != nil {
		return nil, C.CString("Couldn't parse claims JSON: " + err.Error())
	}

	claims.Nonce = Nonce

	// get the signing alg
	alg := jwt.GetSigningMethod("ES512")
	if alg == nil {
		return nil, C.CString("Couldn't find signing method: ES512")
	}

	// create a new token
	token := jwt.NewWithClaims(alg, claims)

	key, err := jwt.ParseECPrivateKeyFromPEM([]byte(ServerPrivateKey))
	if err != nil {
		return nil, C.CString(err.Error())
	}

	var lic string
	if out, err := token.SignedString(key); err == nil {
		lic = out
	} else {
		return nil, C.CString("Error signing token: " + err.Error())
	}

	return C.CString(lic), nil
}

func main() {
}
