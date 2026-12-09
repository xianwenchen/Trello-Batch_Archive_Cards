#define _POSIX_C_SOURCE 200809L

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include <stdint.h>
#include <sys/types.h>

#include <curl/curl.h>
#include <json-c/json.h>

/* ==================================================
   Configuration

   Read from config.txt in the current working directory.
   Expected keys:
       API_KEY=...
       TOKEN=...
       BOARD_NAME=...
       LIST_NAME=...
   ================================================== */

static char API_KEY[512];
static char TOKEN[2048];
static char BOARD_NAME[1024];
static char LIST_NAME[1024];

static const char *API_BASE = "https://api.trello.com/1";

/* ==================================================
   Data structures
   ================================================== */

typedef struct {
    char *data;
    size_t length;
} Buffer;

typedef struct {
    char *id;
    char *name;
    char *description;
    char *url;
    double position;
    int comments;
    int attachments;
    int checklists;
} Card;

typedef struct {
    const char *description;
    size_t count;
} Group;

static CURL *escape_handle = NULL;

/* ==================================================
   Configuration loader
   ================================================== */

static char *trim(char *str)
{
    while (isspace((unsigned char)*str))
        str++;

    char *end = str + strlen(str);

    while (end > str && isspace((unsigned char)end[-1]))
        end--;

    *end = '\0';
    return str;
}

static int set_config_value(const char *key, const char *value)
{
    char *destination = NULL;
    size_t capacity = 0;

    if (strcmp(key, "API_KEY") == 0) {
        destination = API_KEY;
        capacity = sizeof(API_KEY);
    } else if (strcmp(key, "TOKEN") == 0) {
        destination = TOKEN;
        capacity = sizeof(TOKEN);
    } else if (strcmp(key, "BOARD_NAME") == 0) {
        destination = BOARD_NAME;
        capacity = sizeof(BOARD_NAME);
    } else if (strcmp(key, "LIST_NAME") == 0) {
        destination = LIST_NAME;
        capacity = sizeof(LIST_NAME);
    } else {
        fprintf(stderr, "Unknown configuration key: %s\n", key);
        return -1;
    }

    if (strlen(value) >= capacity) {
        fprintf(stderr, "Configuration value too long: %s\n", key);
        return -1;
    }

    strcpy(destination, value);
    return 0;
}

static int load_config(const char *filename)
{
    FILE *file = fopen(filename, "r");

    if (!file) {
        perror(filename);
        return -1;
    }

    char *line = NULL;
    size_t capacity = 0;
    ssize_t length;
    size_t line_number = 0;
    int result = 0;

    while ((length = getline(&line, &capacity, file)) != -1) {
        (void)length;
        line_number++;

        char *content = trim(line);

        /* Ignore blank lines and comments. */
        if (!*content || *content == '#')
            continue;

        char *separator = strchr(content, '=');

        if (!separator) {
            fprintf(stderr, "%s:%zu: Missing '='.\n", filename, line_number);
            result = -1;
            break;
        }

        *separator = '\0';

        char *key = trim(content);
        char *value = trim(separator + 1);

        if (!*key || !*value) {
            fprintf(stderr, "%s:%zu: Empty key or value.\n", filename, line_number);
            result = -1;
            break;
        }

        if (set_config_value(key, value) != 0) {
            fprintf(stderr, "%s:%zu: Invalid configuration.\n", filename, line_number);
            result = -1;
            break;
        }
    }

    if (ferror(file)) {
        perror("Reading configuration");
        result = -1;
    }

    free(line);
    fclose(file);

    if (result != 0)
        return -1;

    if (!API_KEY[0] || !TOKEN[0] || !BOARD_NAME[0] || !LIST_NAME[0]) {
        fprintf(stderr,
                "Missing required configuration. Please set API_KEY, TOKEN, "
                "BOARD_NAME and LIST_NAME in %s.\n",
                filename);
        return -1;
    }

    return 0;
}

/* ==================================================
   JSON helpers
   ================================================== */

static char *string_copy(const char *source)
{
    if (!source)
        source = "";

    char *result = strdup(source);

    if (!result) {
        perror("strdup");
        exit(EXIT_FAILURE);
    }

    return result;
}

static const char *json_string(json_object *object, const char *field)
{
    json_object *value = NULL;

    if (!json_object_object_get_ex(object, field, &value) || !value ||
        json_object_get_type(value) == json_type_null)
        return "";

    return json_object_get_string(value);
}

static int json_integer(json_object *object, const char *field)
{
    json_object *value = NULL;

    if (!json_object_object_get_ex(object, field, &value) || !value ||
        json_object_get_type(value) == json_type_null)
        return 0;

    return json_object_get_int(value);
}

static double json_number(json_object *object, const char *field)
{
    json_object *value = NULL;

    if (!json_object_object_get_ex(object, field, &value) || !value ||
        json_object_get_type(value) == json_type_null)
        return 0.0;

    return json_object_get_double(value);
}

static int json_boolean(json_object *object, const char *field)
{
    json_object *value = NULL;

    if (!json_object_object_get_ex(object, field, &value) || !value ||
        json_object_get_type(value) == json_type_null)
        return 0;

    return json_object_get_boolean(value);
}

/* ==================================================
   HTTP helpers
   ================================================== */

static size_t write_callback(void *contents,
                             size_t size,
                             size_t count,
                             void *user_data)
{
    Buffer *buffer = user_data;

    if (size != 0 && count > SIZE_MAX / size)
        return 0;

    size_t bytes = size * count;

    if (bytes > SIZE_MAX - buffer->length - 1)
        return 0;

    char *new_data = realloc(buffer->data, buffer->length + bytes + 1);

    if (!new_data)
        return 0;

    buffer->data = new_data;
    memcpy(buffer->data + buffer->length, contents, bytes);
    buffer->length += bytes;
    buffer->data[buffer->length] = '\0';

    return bytes;
}

static char *make_url(const char *path, const char *extra_parameters)
{
    char *key = curl_easy_escape(escape_handle, API_KEY, 0);
    char *token = curl_easy_escape(escape_handle, TOKEN, 0);

    if (!key || !token) {
        curl_free(key);
        curl_free(token);
        return NULL;
    }

    size_t length = strlen(API_BASE) + strlen(path) + strlen(key) +
                    strlen(token) + strlen(extra_parameters) + 64;

    char *url = malloc(length);

    if (!url) {
        curl_free(key);
        curl_free(token);
        return NULL;
    }

    snprintf(url, length, "%s%s?key=%s&token=%s%s",
             API_BASE, path, key, token, extra_parameters);

    curl_free(key);
    curl_free(token);

    return url;
}

static int http_request(const char *method, const char *url, Buffer *response)
{
    CURL *curl = curl_easy_init();

    if (!curl) {
        fprintf(stderr, "Could not initialize curl.\n");
        return -1;
    }

    response->data = malloc(1);
    response->length = 0;

    if (!response->data) {
        curl_easy_cleanup(curl);
        return -1;
    }

    response->data[0] = '\0';

    curl_easy_setopt(curl, CURLOPT_URL, url);
    curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, write_callback);
    curl_easy_setopt(curl, CURLOPT_WRITEDATA, response);
    curl_easy_setopt(curl, CURLOPT_FOLLOWLOCATION, 1L);
    curl_easy_setopt(curl, CURLOPT_CONNECTTIMEOUT, 15L);
    curl_easy_setopt(curl, CURLOPT_TIMEOUT, 30L);
    curl_easy_setopt(curl, CURLOPT_NOSIGNAL, 1L);
    curl_easy_setopt(curl, CURLOPT_USERAGENT, "Trello-C-Archive/1.0");
    curl_easy_setopt(curl, CURLOPT_ACCEPT_ENCODING, "");

    if (strcmp(method, "GET") != 0)
        curl_easy_setopt(curl, CURLOPT_CUSTOMREQUEST, method);

    CURLcode curl_result = curl_easy_perform(curl);
    long status = 0;

    curl_easy_getinfo(curl, CURLINFO_RESPONSE_CODE, &status);

    if (curl_result != CURLE_OK) {
        fprintf(stderr, "HTTP error: %s\n", curl_easy_strerror(curl_result));
        curl_easy_cleanup(curl);
        free(response->data);
        response->data = NULL;
        return -1;
    }

    curl_easy_cleanup(curl);

    if (status < 200 || status >= 300) {
        fprintf(stderr, "Trello API returned HTTP %ld:\n%s\n",
                status, response->data);
        free(response->data);
        response->data = NULL;
        return -1;
    }

    return 0;
}

static json_object *api_get_json(const char *path, const char *parameters)
{
    char *url = make_url(path, parameters);

    if (!url) {
        fprintf(stderr, "Could not construct URL.\n");
        return NULL;
    }

    Buffer response = {0};
    int request_result = http_request("GET", url, &response);
    free(url);

    if (request_result != 0)
        return NULL;

    json_object *root = json_tokener_parse(response.data);

    if (!root)
        fprintf(stderr, "Could not parse Trello JSON response.\n");

    free(response.data);
    return root;
}

/* ==================================================
   Board and list lookup
   ================================================== */

static char *find_named_id(json_object *array,
                           const char *name,
                           const char *type)
{
    if (!array || json_object_get_type(array) != json_type_array) {
        fprintf(stderr, "Invalid %s response.\n", type);
        return NULL;
    }

    char *found_id = NULL;
    size_t matches = 0;
    size_t count = json_object_array_length(array);

    for (size_t i = 0; i < count; i++) {
        json_object *item = json_object_array_get_idx(array, i);

        if (json_boolean(item, "closed"))
            continue;

        if (strcmp(json_string(item, "name"), name) != 0)
            continue;

        matches++;

        if (matches == 1)
            found_id = string_copy(json_string(item, "id"));
    }

    if (matches != 1) {
        fprintf(stderr, "Expected one %s named '%s', found %zu.\n",
                type, name, matches);
        free(found_id);
        return NULL;
    }

    return found_id;
}

static char *get_board_id(void)
{
    json_object *boards = api_get_json("/members/me/boards",
                                       "&fields=id,name,closed");

    if (!boards)
        return NULL;

    char *id = find_named_id(boards, BOARD_NAME, "board");
    json_object_put(boards);
    return id;
}

static char *get_list_id(const char *board_id)
{
    char path[512];

    int written = snprintf(path, sizeof(path), "/boards/%s/lists", board_id);

    if (written < 0 || (size_t)written >= sizeof(path)) {
        fprintf(stderr, "Board ID is too long.\n");
        return NULL;
    }

    json_object *lists = api_get_json(path, "&fields=id,name,closed");

    if (!lists)
        return NULL;

    char *id = find_named_id(lists, LIST_NAME, "list");
    json_object_put(lists);
    return id;
}

/* ==================================================
   Card retrieval
   ================================================== */

static Card *get_cards(const char *list_id, size_t *card_count)
{
    *card_count = 0;

    char path[512];
    int written = snprintf(path, sizeof(path), "/lists/%s/cards", list_id);

    if (written < 0 || (size_t)written >= sizeof(path)) {
        fprintf(stderr, "List ID is too long.\n");
        return NULL;
    }

    json_object *array = api_get_json(
        path,
        "&fields=id,name,desc,url,pos,badges&limit=1000"
    );

    if (!array)
        return NULL;

    if (json_object_get_type(array) != json_type_array) {
        fprintf(stderr, "Invalid cards response.\n");
        json_object_put(array);
        return NULL;
    }

    size_t count = json_object_array_length(array);
    Card *cards = calloc(count ? count : 1, sizeof(Card));

    if (!cards) {
        perror("calloc");
        json_object_put(array);
        return NULL;
    }

    for (size_t i = 0; i < count; i++) {
        json_object *object = json_object_array_get_idx(array, i);
        Card *card = &cards[i];

        card->id = string_copy(json_string(object, "id"));
        card->name = string_copy(json_string(object, "name"));
        card->description = string_copy(json_string(object, "desc"));
        card->url = string_copy(json_string(object, "url"));
        card->position = json_number(object, "pos");

        json_object *badges = NULL;

        if (json_object_object_get_ex(object, "badges", &badges) && badges) {
            card->comments = json_integer(badges, "comments");
            card->attachments = json_integer(badges, "attachments");
            card->checklists = json_integer(badges, "checkItems");
        }
    }

    *card_count = count;
    json_object_put(array);
    return cards;
}

static void free_cards(Card *cards, size_t count)
{
    if (!cards)
        return;

    for (size_t i = 0; i < count; i++) {
        free(cards[i].id);
        free(cards[i].name);
        free(cards[i].description);
        free(cards[i].url);
    }

    free(cards);
}

/* ==================================================
   Display and input
   ================================================== */

static void print_card(const Card *card, size_t number)
{
    printf("\n%zu. %s\n", number, card->name);
    printf("   %s\n", card->url);

    if (card->description[0])
        printf("   Description: %.150s\n", card->description);

    if (card->comments || card->attachments || card->checklists) {
        printf("   Additional content:");

        if (card->comments)
            printf(" %d comments", card->comments);
        if (card->attachments)
            printf(" %d attachments", card->attachments);
        if (card->checklists)
            printf(" %d checklist items", card->checklists);

        printf("\n");
    }
}

static int compare_cards(const void *a, const void *b)
{
    const Card *ca = *(Card * const *)a;
    const Card *cb = *(Card * const *)b;

    if (ca->position < cb->position)
        return -1;
    if (ca->position > cb->position)
        return 1;
    return 0;
}

static int read_line(const char *prompt, char *buffer, size_t size)
{
    printf("%s", prompt);
    fflush(stdout);

    if (!fgets(buffer, (int)size, stdin))
        return 0;

    size_t length = strlen(buffer);

    if (length > 0 && buffer[length - 1] == '\n') {
        buffer[--length] = '\0';

        if (length > 0 && buffer[length - 1] == '\r')
            buffer[--length] = '\0';

        return 1;
    }

    if (!feof(stdin)) {
        int c;
        while ((c = getchar()) != '\n' && c != EOF)
            ;

        fprintf(stderr, "Input is too long.\n");
        return -1;
    }

    return 1;
}

static int select_description_group(Group *groups, size_t group_count)
{
    if (group_count == 1)
        return 0;

    printf("\nMultiple descriptions found:\n");

    for (size_t i = 0; i < group_count; i++) {
        printf("\n[%zu] Cards: %zu\nDescription:\n%s\n",
               i + 1,
               groups[i].count,
               groups[i].description[0] ? groups[i].description : "(empty)");
    }

    char input[64];

    if (read_line("\nSelect the description group: ", input, sizeof(input)) != 1)
        return -1;

    char *end = NULL;
    long selection = strtol(input, &end, 10);

    while (end && isspace((unsigned char)*end))
        end++;

    if (!input[0] || (end && *end) || selection < 1 ||
        (size_t)selection > group_count) {
        fprintf(stderr, "Invalid selection.\n");
        return -1;
    }

    return (int)selection - 1;
}

/* ==================================================
   Archive operation
   ================================================== */

static int archive_card(const Card *card)
{
    char path[512];
    int written = snprintf(path, sizeof(path), "/cards/%s", card->id);

    if (written < 0 || (size_t)written >= sizeof(path)) {
        fprintf(stderr, "Card ID is too long.\n");
        return -1;
    }

    char *url = make_url(path, "&closed=true");

    if (!url) {
        fprintf(stderr, "Could not construct archive URL.\n");
        return -1;
    }

    Buffer response = {0};
    int result = http_request("PUT", url, &response);

    free(url);
    free(response.data);

    return result;
}

/* ==================================================
   Main application logic
   ================================================== */

static int run(void)
{
    char *board_id = NULL;
    char *list_id = NULL;
    Card *cards = NULL;
    Card **selected = NULL;
    Group *groups = NULL;

    size_t card_count = 0;
    size_t group_count = 0;
    size_t selected_count = 0;

    int result = EXIT_FAILURE;

    printf("Connecting to Trello...\n");

    board_id = get_board_id();
    if (!board_id)
        goto cleanup;

    list_id = get_list_id(board_id);
    if (!list_id)
        goto cleanup;

    cards = get_cards(list_id, &card_count);
    if (!cards)
        goto cleanup;

    printf("\nBoard: %s\n", BOARD_NAME);
    printf("List:  %s\n", LIST_NAME);
    printf("Total cards: %zu\n", card_count);

    char title[4096];

    if (read_line("\nEnter the exact card title: ", title, sizeof(title)) != 1)
        goto cleanup;

    if (!title[0]) {
        printf("No title entered.\n");
        goto cleanup;
    }

    groups = calloc(card_count ? card_count : 1, sizeof(Group));

    if (!groups) {
        perror("calloc");
        goto cleanup;
    }

    /* Group cards with the requested title by description. */
    for (size_t i = 0; i < card_count; i++) {
        Card *card = &cards[i];

        if (strcmp(card->name, title) != 0)
            continue;

        size_t group_index;

        for (group_index = 0; group_index < group_count; group_index++) {
            if (strcmp(groups[group_index].description, card->description) == 0)
                break;
        }

        if (group_index == group_count) {
            groups[group_count].description = card->description;
            groups[group_count].count = 0;
            group_count++;
        }

        groups[group_index].count++;
    }

    if (group_count == 0) {
        printf("No matching cards found.\n");
        result = EXIT_SUCCESS;
        goto cleanup;
    }

    int description_index = select_description_group(groups, group_count);

    if (description_index < 0)
        goto cleanup;

    const char *description = groups[description_index].description;

    selected = calloc(card_count ? card_count : 1, sizeof(Card *));

    if (!selected) {
        perror("calloc");
        goto cleanup;
    }

    /* Select every card with the exact title and selected description. */
    for (size_t i = 0; i < card_count; i++) {
        Card *card = &cards[i];

        if (strcmp(card->name, title) != 0)
            continue;

        if (strcmp(card->description, description) != 0)
            continue;

        selected[selected_count++] = card;
    }

    qsort(selected, selected_count, sizeof(Card *), compare_cards);

    printf("\nFound %zu matching cards:\n", selected_count);

    for (size_t i = 0; i < selected_count; i++)
        print_card(selected[i], i + 1);

    /* No confirmation prompt: archive every matching card immediately. */
    printf("\nArchiving all %zu matching cards...\n\n", selected_count);

    size_t archived = 0;

    for (size_t i = 0; i < selected_count; i++) {
        Card *card = selected[i];

        if (archive_card(card) != 0) {
            fprintf(stderr, "Failed to archive: %s\n", card->url);
            break;
        }

        archived++;
        printf("Archived: %s\n", card->url);
    }

    printf("\nFinished. Archived %zu of %zu cards.\n",
           archived, selected_count);

    result = archived == selected_count ? EXIT_SUCCESS : EXIT_FAILURE;

cleanup:
    free(board_id);
    free(list_id);
    free(groups);
    free(selected);
    free_cards(cards, card_count);

    return result;
}

int main(void)
{
    if (load_config("config.txt") != 0)
        return EXIT_FAILURE;

    if (curl_global_init(CURL_GLOBAL_DEFAULT) != CURLE_OK) {
        fprintf(stderr, "Could not initialize libcurl.\n");
        return EXIT_FAILURE;
    }

    escape_handle = curl_easy_init();

    if (!escape_handle) {
        fprintf(stderr, "Could not initialize curl handle.\n");
        curl_global_cleanup();
        return EXIT_FAILURE;
    }

    int result = run();

    curl_easy_cleanup(escape_handle);
    curl_global_cleanup();

    return result;
}
